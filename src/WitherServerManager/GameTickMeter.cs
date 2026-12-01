using System.Diagnostics;
using System.Globalization;

namespace WitherServerManager;

internal sealed class GameTickMeter
{
    internal const string Command = "time query gametime";
    const string Reply = "The time is ";
    static readonly long Interval = 5 * Stopwatch.Frequency;
    static readonly long ReplyTimeout = 3 * Stopwatch.Frequency;
    long nextRequest, awaitingSince, lastSample;
    int lastGameTime, missed;
    double? rate;

    internal bool TryRequest(long now)
    {
        if (now < nextRequest || lastSample == 0 && missed >= 2) return false;
        if (awaitingSince != 0 && ++missed >= 2 && lastSample == 0) return false;
        awaitingSince = now;
        nextRequest = now + (missed >= 2 ? 3 * Interval : Interval);
        return true;
    }

    internal void ManualTimeCommand(long now)
    {
        // Leave the reply in the console when the user has asked the server for the time.
        awaitingSince = 0;
        nextRequest = now + Interval;
    }

    internal bool Consume(string line, long now)
    {
        if (awaitingSince == 0 || now - awaitingSince > ReplyTimeout ||
            !line.Contains(Reply, StringComparison.Ordinal)) return false;
        var message = ConsoleFrame.LogMessage(line);
        if (!message.StartsWith(Reply, StringComparison.Ordinal) ||
            !int.TryParse(message.AsSpan(Reply.Length), NumberStyles.None, CultureInfo.InvariantCulture, out int gameTime) ||
            gameTime == int.MaxValue) return false;
        awaitingSince = 0;
        missed = 0;
        if (lastSample != 0 && now - lastSample < 3 * Interval)
        {
            long elapsedTicks = gameTime - (long)lastGameTime;
            if (elapsedTicks < 0 && lastGameTime > int.MaxValue - 150_000 && gameTime < 150_000)
                elapsedTicks += int.MaxValue;
            double measured = elapsedTicks / Stopwatch.GetElapsedTime(lastSample, now).TotalSeconds;
            rate = measured is >= 0 and <= 10000 ? measured : null;
        }
        else rate = null;
        lastSample = now;
        lastGameTime = gameTime;
        return true;
    }

    internal double? Read(long now) => now - lastSample < 3 * Interval ? rate : null;
}
