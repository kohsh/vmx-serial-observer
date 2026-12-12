// One running VMX Deck per user session; a second launch wakes the first.

namespace VmxDeck.Mixer;

/// <summary>A named mutex says who is first; a named event lets a later
/// launch ask the first one to show itself.</summary>
internal sealed class SingleInstance : IDisposable
{
    private readonly Mutex _mutex;
    private readonly EventWaitHandle _show;
    private readonly RegisteredWaitHandle? _wait;

    /// <summary>Claims <paramref name="name"/>; <paramref name="onShow"/> runs
    /// (on a pool thread) when a later launch calls <see cref="SignalFirst"/>.</summary>
    public SingleInstance(string name, Action onShow)
    {
        _mutex = new Mutex(initiallyOwned: true, @"Local\" + name + ".Instance", out var createdNew);
        IsFirst = createdNew;
        _show = new EventWaitHandle(false, EventResetMode.AutoReset, @"Local\" + name + ".Show");
        if (IsFirst)
        {
            _wait = ThreadPool.RegisterWaitForSingleObject(
                _show, (_, _) => onShow(), null, Timeout.Infinite, executeOnlyOnce: false);
        }
    }

    /// <summary>True if no other instance was running.</summary>
    public bool IsFirst { get; }

    /// <summary>Asks the first instance to show its flyout.</summary>
    public void SignalFirst() => _show.Set();

    /// <inheritdoc/>
    public void Dispose()
    {
        _wait?.Unregister(null);
        _show.Dispose();
        if (IsFirst)
        {
            _mutex.ReleaseMutex();
        }
        _mutex.Dispose();
    }
}
