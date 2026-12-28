# Patches to Tracktion Engine

`CMakeLists.txt` applies every `tracktion-*.patch` here to `libs/tracktion_engine` when the
project is configured (`git apply`, skipped when already applied). The submodule stays on the
upstream commit; these are the changes Imp needs on top of it. If the submodule is updated and a
patch no longer applies, configuring stops with an error: check whether upstream fixed it, then
drop or redo the patch (`git -C libs/tracktion_engine diff > patches/<name>.patch`).

## tracktion-timestretch-timing.patch

Audio that follows the tempo (loops, warped clips) played out of time whenever the project tempo
differed from the clip's:

- **Drift.** The Signalsmith stretcher read `round(256 / speed)` source frames per 256-frame block,
  so the rounding error added up: at 100 BPM for a 120 BPM loop the audio slid ~1.5 ms per second
  away from the beat (over 200 ms in a 3-minute song). The fraction is now carried over.
- **Start offset.** The reader primed the stretcher at speed 1 when it was created and never again
  once the real speed arrived, and it counted the latency it discards in source frames instead
  of output frames. Depending on where playback started, the audio came out up to ~90 ms early
  or late (at half speed). It now primes on the first read, with the latency at the current speed
  (`inputLatency + outputLatency × speed`, as `SignalsmithStretch::outputSeekLength`), and
  discards that many output frames.

Checked by `IMP_TEST_ONLY=warp` ("o loop fica no tempo"): under 4 ms at 80, 100 and 150 BPM, from
the start and from the middle, with no drift over 13 s. SoundTouch ("leve" quality) is not
changed by this patch.

## tracktion-render-job-race.patch

Render jobs (the reversed copy of a clip, and other proxy files) run on Tracktion's thread pool
and can need several `runJob` calls. When a job was cancelled (reverse turned off right after
turning it on, or the clip deleted while its copy was rendering), the job was deleted as soon as
it wasn't running, even if the pool still had it queued for its next call. The pool then ran the
deleted job and the app crashed ("pure virtual method called" or a segfault). The job is now taken
out of the pool before it is let go of; if it is running, the message is retried later as before.

Checked by `IMP_TEST_ONLY=reverse` ("inverter e desinverter rapido": 60 quick reverse toggles and
deletes; `IMP_TEST_ROUNDS=5` repeats it). Without the patch it crashed on every run.

## tracktion-audiofile-shared-path.patch

The other half of the same crash, on Windows only: turning reverse on and off quickly corrupted the
heap (0xC0000374). On Windows JUCE converts a path to UTF-16 inside the `juce::File`'s own string, so
even a "read" such as `deleteFile()` changes the object. When a render job was cancelled, the message
thread deleted `job->proxy` while the job's thread was using the same `AudioFile`: both rewrote the
string and it was freed twice. `AudioFile::getFile()` now returns a copy, and `AudioFile` itself works
on copies, so threads that share an `AudioFile` never touch the same string.

Checked by `IMP_TEST_ONLY=reverse` on Windows, where `IMP_TEST_ROUNDS=15` crashed on 20 of 22 runs.
ThreadSanitizer and AddressSanitizer on Linux don't see it: there the path needs no conversion.

## tracktion-soundtouch-peakfinder.patch

SoundTouch's BPM detection (used when audio is imported) read one value past the end of its
correlation buffer while looking for the edges of a peak (`PeakFinder::findCrossingLevel`).
AddressSanitizer stops on it, which hides any other problem in the same run. The loop now stops
before the last value.
