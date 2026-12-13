namespace WitherSetup;

internal sealed class SetupProgressMailbox(CancellationTokenSource? cancellation = null) : IProgress<SetupProgress>
{
    SetupProgress? pending;

    readonly object gate = new();
    bool committing;

    public void Report(SetupProgress value)
    {
        if (value.Percent >= 86 && cancellation is not null)
        {
            // The engine reports this boundary synchronously, before writing the final files.
            lock (gate)
            {
                cancellation.Token.ThrowIfCancellationRequested();
                committing = true;
            }
        }
        Interlocked.Exchange(ref pending, value);
    }

    internal bool TryCancel()
    {
        lock (gate)
        {
            if (committing || cancellation is null || cancellation.IsCancellationRequested) return false;
            cancellation.Cancel();
            return true;
        }
    }

    internal SetupProgress? Take() => Interlocked.Exchange(ref pending, null);
}

