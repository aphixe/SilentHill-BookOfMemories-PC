# Help test the Zone 7 Butcher encounter

[Report results on issue #17](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/17). Our biggest unresolved bug is a crash or freeze around the Butcher fight and the next doorway. We keep hitting cybersecurity restrictions when asking AI tools for debugging help. You can still help by testing normal gameplay or comparing redacted logs. Please respect your tool’s limits.

## Retest on v0.3.41

Please note whether **Cheats → No Keys Required** was enabled. This US 1.01 option is off by default. The single-player diagnostic test with keyless doors ended cleanly after two door attempts. We still need a full fight and exit with normal keys. Both modes now include the same cleanup protection.

## Earlier v0.3.40 tests

The US 1.01 update guards audio playback, missing textures and weapon trails. A diagnostic replay crossed the problem doorway and reached “Destroy Steel First”. That test bypassed the lock. The release keeps normal key requirements. Please confirm whether you can defeat the Butcher, cross the door and move in the next room in one run.

## Earlier reports

On a US 1.01 diagnostic build, a player defeated the Butcher, moved again, then crashed at the next door. A second test froze on room entry at “Destroy Steel First”. We don’t know whether these failures share a cause. Neither run confirmed control in the next room. v0.3.39 changes loading timing only.

## Try one continuous run

1. Back up your save and use a copy. Record your OS, Setup version, game region and update, DLC and room objective.
2. Load Zone 7. Note the route, whether the Butcher grabs or throws you, and whether control returns.
3. After defeating him, move, cross the next doorway and try moving in the new room. Report the last successful step even if the whole run works.
4. For a freeze, note how long you waited and whether sound or animation continued. For a crash, note if the window closed. Include the last relevant log lines and a short clip if possible. Remove usernames and personal paths. Keep game files, keys and firmware private.

If you can compare v0.3.39 and v0.3.40, use separate installs and copies of the same save. Note any route differences and successes per attempt.

## Prompt to give an AI assistant

> Help me write a reproducible gameplay bug report for issue #17. Use only the observations and redacted log excerpts I provide below. Make a timeline covering room entry, grab or throw, defeat, movement, doorway and control in the next room. Mark missing observations as unknown. Compare successful and failed runs. Identify the earliest observed difference, separate facts from hypotheses, and suggest one ordinary gameplay test that changes a single variable. Do not assume the last log line explains the failure.
>
> Build, game version, platform and DLC:
>
> Steps and observations for each run:
>
> Redacted log excerpts:
