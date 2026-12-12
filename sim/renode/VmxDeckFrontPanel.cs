//
// VmxDeckFrontPanel.cs — Custom Renode peripheral emulating the GMT020-02 (ST7789VW)
// SPI1 LCD, two quadrature rotary encoders (TIM3/TIM4 + PB3/PB8), TIM2_CH2 PWM
// backlight readout, and PC13 LED, bridged over localhost TCP to client_front_panel_sim.
//
using System;
using System.Collections.Generic;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Threading;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.SPI;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    public class VmxDeckFrontPanel : ISPIPeripheral, IGPIOReceiver, INumberedGPIOOutput, IDisposable
    {
        // Panel size in pixels, set per board in the platform description
        // (`width:` / `height:` on the panel) to match the board package's
        // VMXDECK_BOARD_DISPLAY_WIDTH / VMXDECK_BOARD_DISPLAY_HEIGHT.
        public int LcdWidth { get; }
        public int LcdHeight { get; }

        // Input GPIO indices (wired from STM32 GPIOA/C -> panel@N)
        private const int PinCs  = 0; // PA2  (active-low)
        private const int PinDc  = 1; // PA3  (0 = cmd, 1 = data)
        private const int PinRst = 2; // PA4  (active-low)
        private const int PinLed = 3; // PC13 (active-low)

        // Output GPIO indices (wired from panel@N -> timer3/4 & gpioPortB)
        public const int OutEnc1A  = 0; // -> timer3@0
        public const int OutEnc1B  = 1; // -> timer3@1
        public const int OutEnc1Sw = 2; // -> gpioPortB@3 (active-low, idle HIGH)
        public const int OutEnc2A  = 3; // -> timer4@0
        public const int OutEnc2B  = 4; // -> timer4@1
        public const int OutEnc2Sw = 5; // -> gpioPortB@8 (active-low, idle HIGH)

        // Standard Gray-code 4-state quadrature table (A, B)
        private static readonly bool[,] QuadTable = new bool[4, 2]
        {
            { false, false },
            { true,  false },
            { true,  true  },
            { false, true  }
        };

        private readonly IMachine machine;
        private readonly object fbLock = new object();
        private readonly ushort[] framebuffer;

        private bool csLow = false;
        private bool dcData = true;
        private bool ledOn = false;
        private bool displayOn = false;
        private bool dirty = false;

        private byte currentCmd = 0;
        private readonly byte[] cmdParamBuf = new byte[8];
        private int cmdParamIdx = 0;

        private int colStart = 0;
        private int colEnd;
        private int rowStart = 0;
        private int rowEnd;
        private int curX = 0;
        private int curY = 0;
        private bool hasHighByte = false;
        private byte highByte = 0;

        private int enc1Phase = 0;
        private int enc2Phase = 0;

        private long spiBytesRx = 0;
        private long pixelsWritten = 0;
        private long ramwrCount = 0;

        private TcpListener tcpListener;
        private Thread acceptThread;
        private Thread streamThread;
        private volatile bool running = false;
        private readonly object clientLock = new object();
        private TcpClient activeClient;
        private NetworkStream activeStream;

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }

        public VmxDeckFrontPanel(IMachine machine, int port = 9100, int width = 320, int height = 240)
        {
            if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
            {
                throw new ArgumentException($"Invalid panel size {width}x{height}");
            }
            this.machine = machine;
            LcdWidth = width;
            LcdHeight = height;
            framebuffer = new ushort[width * height];
            colEnd = width - 1;
            rowEnd = height - 1;

            var conns = new Dictionary<int, IGPIO>();
            for (int i = 0; i < 6; ++i)
            {
                conns[i] = new GPIO();
            }
            Connections = conns;

            // Buttons idle HIGH (internal STM32 pull-up, active-low switch).
            Connections[OutEnc1Sw].Set(true);
            Connections[OutEnc2Sw].Set(true);
            Connections[OutEnc1A].Set(false);
            Connections[OutEnc1B].Set(false);
            Connections[OutEnc2A].Set(false);
            Connections[OutEnc2B].Set(false);

            if (port > 0)
            {
                StartTcpServer(port);
            }
        }

        public void Reset()
        {
            lock (fbLock)
            {
                Array.Clear(framebuffer, 0, framebuffer.Length);
                dirty = true;
            }
            csLow = false;
            dcData = true;
            displayOn = false;
            currentCmd = 0;
            cmdParamIdx = 0;
            hasHighByte = false;
            colStart = 0;
            colEnd = LcdWidth - 1;
            rowStart = 0;
            rowEnd = LcdHeight - 1;
            curX = 0;
            curY = 0;
            Connections[OutEnc1Sw].Set(true);
            Connections[OutEnc2Sw].Set(true);
        }

        public void OnGPIO(int number, bool value)
        {
            switch (number)
            {
                case PinCs:
                    csLow = !value;
                    break;
                case PinDc:
                    dcData = value;
                    break;
                case PinRst:
                    if (!value)
                    {
                        displayOn = false;
                        hasHighByte = false;
                    }
                    break;
                case PinLed:
                    // PC13 is active-low on Black Pill
                    bool nextLed = !value;
                    if (nextLed != ledOn)
                    {
                        ledOn = nextLed;
                        dirty = true;
                    }
                    break;
            }
        }

        public byte Transmit(byte data)
        {
            spiBytesRx++;

            if (!dcData)
            {
                currentCmd = data;
                cmdParamIdx = 0;
                hasHighByte = false;

                if (currentCmd == 0x29) // DISPON
                {
                    displayOn = true;
                    dirty = true;
                }
                else if (currentCmd == 0x28) // DISPOFF
                {
                    displayOn = false;
                    dirty = true;
                }
                else if (currentCmd == 0x2C) // RAMWR
                {
                    curX = colStart;
                    curY = rowStart;
                    ramwrCount++;
                }
                return 0xFF;
            }

            switch (currentCmd)
            {
                case 0x2A: // CASET
                    if (cmdParamIdx < 4)
                    {
                        cmdParamBuf[cmdParamIdx++] = data;
                        if (cmdParamIdx == 4)
                        {
                            colStart = (cmdParamBuf[0] << 8) | cmdParamBuf[1];
                            colEnd   = (cmdParamBuf[2] << 8) | cmdParamBuf[3];
                            if (colStart < 0) colStart = 0;
                            if (colEnd >= LcdWidth) colEnd = LcdWidth - 1;
                        }
                    }
                    break;

                case 0x2B: // RASET
                    if (cmdParamIdx < 4)
                    {
                        cmdParamBuf[cmdParamIdx++] = data;
                        if (cmdParamIdx == 4)
                        {
                            rowStart = (cmdParamBuf[0] << 8) | cmdParamBuf[1];
                            rowEnd   = (cmdParamBuf[2] << 8) | cmdParamBuf[3];
                            if (rowStart < 0) rowStart = 0;
                            if (rowEnd >= LcdHeight) rowEnd = LcdHeight - 1;
                        }
                    }
                    break;

                case 0x2C: // RAMWR — big-endian RGB565 pixels on wire
                    if (!hasHighByte)
                    {
                        highByte = data;
                        hasHighByte = true;
                    }
                    else
                    {
                        ushort rgb565 = (ushort)((highByte << 8) | data);
                        hasHighByte = false;

                        if (curX >= 0 && curX < LcdWidth && curY >= 0 && curY < LcdHeight)
                        {
                            lock (fbLock)
                            {
                                framebuffer[curY * LcdWidth + curX] = rgb565;
                                dirty = true;
                            }
                            pixelsWritten++;
                        }

                        curX++;
                        if (curX > colEnd)
                        {
                            curX = colStart;
                            curY++;
                            if (curY > rowEnd)
                            {
                                curY = rowStart;
                            }
                        }
                    }
                    break;

                default:
                    break;
            }

            return 0xFF;
        }

        public void FinishTransmission()
        {
            hasHighByte = false;
        }

        // ==== Monitor / Script & TCP Input Injection Helpers ====

        public void TurnEncoder1(int detents)
        {
            InjectEncoderDetents(1, detents);
        }

        public void TurnEncoder2(int detents)
        {
            InjectEncoderDetents(2, detents);
        }

        public void SetButton1(bool pressed)
        {
            // Active-low pushbutton on PB8 (synchronized with emulation thread)
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                Connections[OutEnc1Sw].Set(!pressed);
            });
        }

        public void SetButton2(bool pressed)
        {
            // Active-low pushbutton on PB3 (synchronized with emulation thread)
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                Connections[OutEnc2Sw].Set(!pressed);
            });
        }

        public void PulseButton(int btnId, int durationMs)
        {
            int pin = (btnId == 1) ? OutEnc1Sw : OutEnc2Sw;
            if (durationMs < 10) durationMs = 10;
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                Connections[pin].Set(false);
                machine.ScheduleAction(TimeInterval.FromMilliseconds((ulong)durationMs), __ =>
                {
                    Connections[pin].Set(true);
                });
            });
        }

        public long GetSpiBytesRx() => spiBytesRx;
        public long GetPixelsWritten() => pixelsWritten;
        public long GetRamwrCount() => ramwrCount;
        public bool IsDisplayOn() => displayOn;
        public bool IsLedOn() => ledOn;

        public int GetNonBlackPixels()
        {
            int count = 0;
            lock (fbLock)
            {
                for (int i = 0; i < framebuffer.Length; ++i)
                {
                    if (framebuffer[i] != 0)
                    {
                        count++;
                    }
                }
            }
            return count;
        }

        public int GetUniqueColors()
        {
            var set = new HashSet<ushort>();
            lock (fbLock)
            {
                for (int i = 0; i < framebuffer.Length; ++i)
                {
                    set.Add(framebuffer[i]);
                }
            }
            return set.Count;
        }

        public void SaveFramebufferPpm(string path)
        {
            byte[] rgb = new byte[LcdWidth * LcdHeight * 3];
            lock (fbLock)
            {
                for (int i = 0; i < framebuffer.Length; ++i)
                {
                    ushort px = framebuffer[i];
                    byte r = (byte)(((px >> 11) & 0x1F) * 255 / 31);
                    byte g = (byte)(((px >> 5)  & 0x3F) * 255 / 63);
                    byte b = (byte)(( px        & 0x1F) * 255 / 31);
                    rgb[i * 3 + 0] = r;
                    rgb[i * 3 + 1] = g;
                    rgb[i * 3 + 2] = b;
                }
            }
            using (var fs = File.Create(path))
            {
                var header = System.Text.Encoding.ASCII.GetBytes($"P6\n{LcdWidth} {LcdHeight}\n255\n");
                fs.Write(header, 0, header.Length);
                fs.Write(rgb, 0, rgb.Length);
            }
        }

        private byte ReadBacklightPercent()
        {
            try
            {
                // TIM2 base = 0x40000000, CCR2 offset = 0x38 (0..100 duty on PA1 / TIM2_CH2)
                uint ccr2 = machine.SystemBus.ReadDoubleWord(0x40000038UL);
                if (ccr2 > 100) ccr2 = 100;
                return (byte)ccr2;
            }
            catch
            {
                return 100;
            }
        }

        private void InjectEncoderDetents(int encId, int detents)
        {
            if (detents == 0)
            {
                return;
            }

            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                int steps = Math.Abs(detents) * 4;
                int dir = detents > 0 ? 1 : -1;

                // TIM4->CNT = 0x40000824 (Encoder 1), TIM3->CNT = 0x40000424 (Encoder 2)
                uint timerCntAddr = (encId == 1) ? 0x40000824U : 0x40000424U;
                try
                {
                    uint cnt = machine.SystemBus.ReadDoubleWord(timerCntAddr);
                    uint next = (uint)((cnt + (uint)(detents * 4)) & 0xFFFFU);
                    machine.SystemBus.WriteDoubleWord(timerCntAddr, next);
                }
                catch (Exception ex)
                {
                    this.Log(LogLevel.Warning, "Failed to update encoder timer CNT: {0}", ex.Message);
                }

                for (int i = 0; i < steps; ++i)
                {
                    if (encId == 1)
                    {
                        enc1Phase = (enc1Phase + dir + 4) & 3;
                        Connections[OutEnc1A].Set(QuadTable[enc1Phase, 0]);
                        Connections[OutEnc1B].Set(QuadTable[enc1Phase, 1]);
                    }
                    else
                    {
                        enc2Phase = (enc2Phase + dir + 4) & 3;
                        Connections[OutEnc2A].Set(QuadTable[enc2Phase, 0]);
                        Connections[OutEnc2B].Set(QuadTable[enc2Phase, 1]);
                    }
                }
            });
        }

        // ==== Localhost TCP Server for client_front_panel_sim GUI ====

        private void StartTcpServer(int port)
        {
            try
            {
                tcpListener = new TcpListener(IPAddress.Loopback, port);
                tcpListener.Start();
                running = true;

                acceptThread = new Thread(AcceptLoop) { IsBackground = true, Name = "VmxDeckPanelAccept" };
                acceptThread.Start();

                streamThread = new Thread(StreamLoop) { IsBackground = true, Name = "VmxDeckPanelStream" };
                streamThread.Start();

                this.Log(LogLevel.Info, "VmxDeckFrontPanel TCP bridge listening on 127.0.0.1:{0}", port);
            }
            catch (Exception ex)
            {
                this.Log(LogLevel.Warning, "Could not start VmxDeckFrontPanel TCP server on port {0}: {1}", port, ex.Message);
            }
        }

        private void SyncIdleButtons()
        {
            // Ensure active-low buttons idle HIGH after Renode wires .repl GPIO connections.
            machine.LocalTimeSource.ExecuteInNearestSyncedState(_ =>
            {
                Connections[OutEnc1Sw].Set(true);
                Connections[OutEnc2Sw].Set(true);
            });
        }

        private void AcceptLoop()
        {
            while (running)
            {
                try
                {
                    var client = tcpListener.AcceptTcpClient();
                    client.NoDelay = true;
                    SyncIdleButtons();
                    lock (clientLock)
                    {
                        CloseClientLocked();
                        activeClient = client;
                        activeStream = client.GetStream();
                        dirty = true;
                    }
                    this.Log(LogLevel.Info, "client_front_panel_sim connected");
                    ReadClientCommands(client);
                }
                catch
                {
                    if (!running) break;
                    Thread.Sleep(50);
                }
            }
        }

        private void ReadClientCommands(TcpClient client)
        {
            var buf = new byte[4];
            try
            {
                var stream = client.GetStream();
                while (running && client.Connected)
                {
                    int got = 0;
                    while (got < 4)
                    {
                        int n = stream.Read(buf, got, 4 - got);
                        if (n <= 0) return;
                        got += n;
                    }

                    byte kind = buf[0];
                    if (kind == (byte)'E')
                    {
                        int encId = buf[1];
                        sbyte detents = unchecked((sbyte)buf[2]);
                        InjectEncoderDetents(encId, detents);
                    }
                    else if (kind == (byte)'B')
                    {
                        int btnId = buf[1];
                        bool pressed = (buf[2] != 0);
                        if (btnId == 1) SetButton1(pressed);
                        else if (btnId == 2) SetButton2(pressed);
                    }
                    else if (kind == (byte)'P')
                    {
                        // Deterministic virtual-time button pulse: buf[2] = duration in 10 ms units.
                        int btnId = buf[1];
                        int durationMs = buf[2] * 10;
                        if (btnId == 1 || btnId == 2)
                        {
                            PulseButton(btnId, durationMs);
                        }
                    }
                }
            }
            catch
            {
                // Client disconnected
            }
            finally
            {
                lock (clientLock)
                {
                    if (ReferenceEquals(activeClient, client))
                    {
                        CloseClientLocked();
                    }
                }
            }
        }

        private void StreamLoop()
        {
            byte[] packet = new byte[8 + LcdWidth * LcdHeight * 2];
            byte lastBacklight = 255;

            while (running)
            {
                Thread.Sleep(33); // ~30 FPS stream to host GUI
                byte bl = ReadBacklightPercent();
                bool sendNow = dirty || (bl != lastBacklight);
                if (!sendNow) continue;

                NetworkStream stream;
                lock (clientLock)
                {
                    stream = activeStream;
                }
                if (stream == null) continue;

                lastBacklight = bl;
                packet[0] = (byte)'V';
                packet[1] = (byte)'F';
                packet[2] = ledOn ? (byte)1 : (byte)0;
                packet[3] = bl;
                packet[4] = (byte)(LcdWidth & 0xFF);
                packet[5] = (byte)((LcdWidth >> 8) & 0xFF);
                packet[6] = (byte)(LcdHeight & 0xFF);
                packet[7] = (byte)((LcdHeight >> 8) & 0xFF);

                lock (fbLock)
                {
                    Buffer.BlockCopy(framebuffer, 0, packet, 8, LcdWidth * LcdHeight * 2);
                    dirty = false;
                }

                try
                {
                    stream.Write(packet, 0, packet.Length);
                }
                catch
                {
                    lock (clientLock)
                    {
                        CloseClientLocked();
                    }
                }
            }
        }

        private void CloseClientLocked()
        {
            try { activeStream?.Dispose(); } catch { }
            try { activeClient?.Close(); } catch { }
            activeStream = null;
            activeClient = null;
        }

        public void Dispose()
        {
            running = false;
            try { tcpListener?.Stop(); } catch { }
            lock (clientLock)
            {
                CloseClientLocked();
            }
        }
    }
}
