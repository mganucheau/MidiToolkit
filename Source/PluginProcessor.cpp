#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Theme.h"
#include "LibraryStore.h"
#include <algorithm>
#include <cmath>

namespace pflow {

MidiToolkitProcessor::MidiToolkitProcessor()
   // Logic AU MIDI FX has no audio buses. The Live VST3 has stereo in and out
   // so Ableton will open it and pass a keyboard through to the instrument.
   #if defined(MIDITOOLKIT_FX_LIVE_VST3)
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
   #elif JucePlugin_IsMidiEffect
    : AudioProcessor(BusesProperties())
   #else
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
   #endif
{
    // Stable, automatable parameters (IDs are append-only — see HostParams.h).
    hostParams_.create(*this);
    hostParams_.onHostChange = [this] { triggerAsyncUpdate(); };

    library_.load();
    applyLibraryToMemory();
    applySharedUiSessionFromLibrary();
    lockMidiFxPassthrough();
}

MidiToolkitProcessor::~MidiToolkitProcessor()
{
    cancelPendingUpdate();
    hostParams_.onHostChange = nullptr;
    onHostParamsChanged = nullptr;
    onHostBrowserIndex = nullptr;
    // Favorites + last workspace live in Application Support — flush on teardown.
    persistSharedUiSession();
    syncLibraryFromMemory();
    library_.flush();
}

void MidiToolkitProcessor::applyLibraryToMemory()
{
    starredFiles = library_.starredFiles;
    starredFolders = library_.starredFolders;
    savedSearches = library_.savedSearches;
}

void MidiToolkitProcessor::applySharedUiSessionFromLibrary()
{
    if (!library_.hasUiSession)
        return;

    const auto& s = library_.uiSession;
    lastBrowserDir = s.lastBrowserDir;
    savedBrowserDirs = s.savedBrowserDirs;
    savedLibraries = s.savedLibraries;
    if (savedLibraries.empty())
    {
        for (const auto& path : savedBrowserDirs)
        {
            SavedLibraryFolder folder;
            folder.path = path;
            savedLibraries.push_back(std::move(folder));
        }
    }
    else if (savedBrowserDirs.isEmpty())
    {
        for (const auto& folder : savedLibraries)
            if (folder.path.isNotEmpty())
                savedBrowserDirs.add(folder.path);
    }
    browseMode = juce::jlimit(0, 3, s.browseMode);
    starredFilter = s.starredFilter;
    includeSubdirs = s.includeSubdirs;
    browserSessionSearch = s.browserSessionSearch;
    selectedClipPath = s.selectedClipPath;
    activeSavedSearchIdx = s.activeSavedSearchIdx;
    browserResultPaths = s.browserResultPaths;
    columnVisibility = s.columnVisibility;
    nameColumnWidth = juce::jlimit(120, 2400, s.nameColumnWidth);
    browserPaneW = juce::jmax(0, s.browserPaneW);
    editorOpen = s.editorOpen;
    effectsOpen = s.effectsOpen;
    previewOpen = s.previewOpen;
    sidebarCollapsed = s.sidebarCollapsed;
    // Passthrough = effect mode (transform input). Off = generate-only output.
    passthrough = s.passthrough;
    passthroughActive.store(passthrough);

    tweaks().density.store(juce::jlimit(0, 1, s.tweakDensity));
    tweaks().size.store(juce::jlimit(0, kNumContentSizes - 1, s.tweakSize));
    tweaks().textScalePct.store(juce::jlimit(60, 150, s.tweakTextScalePct));
    tweaks().appearance.store(juce::jlimit(0, 2, s.tweakAppearance));
    tweaks().lightTheme.store(juce::jlimit(0, kNumThemesPerFamily - 1, s.tweakLightTheme));
    tweaks().darkTheme.store(juce::jlimit(0, kNumThemesPerFamily - 1, s.tweakDarkTheme));
    tweaks().showTooltips.store(s.tweakShowTooltips != 0 ? 1 : 0);
    tweaks().fontFamily.store(juce::jlimit(0, (int) FontFamily::Count - 1, s.tweakFontFamily));
    tweaks().surfaceStyle.store(juce::jlimit(0, (int) SurfaceStyle::Count - 1, s.tweakSurfaceStyle));
    tweaks().alternateRows.store(s.tweakAlternateRows != 0 ? 1 : 0);
    tweaks().contrastPct.store(juce::jlimit(50, 400, s.tweakContrastPct));
    tweaks().noteLabels.store(s.tweakNoteLabels != 0 ? 1 : 0);
    tweaks().customPrimary.store(s.tweakCustomPrimary);
    tweaks().customSecondary.store(s.tweakCustomSecondary);

    hasDefaultView = s.hasDefaultView;
    defEditorOpen = s.defEditorOpen;
    defEffectsOpen = s.defEffectsOpen;
    defPreviewOpen = s.defPreviewOpen;
    defSidebarCollapsed = s.defSidebarCollapsed;
    defPassthrough = s.defPassthrough;
    defColumns = s.defColumns;
    defNameColumnWidth = s.defNameColumnWidth;
    defWindowW = s.defWindowW;
    defWindowH = s.defWindowH;
    defTweakSize = s.defTweakSize;
    defTweakTextScalePct = s.defTweakTextScalePct;
    defTweakDensity = s.defTweakDensity;
    defTweakAppearance = s.defTweakAppearance;
}

void MidiToolkitProcessor::lockMidiFxPassthrough()
{
    // Kept for call-site compatibility. Routing follows `passthrough` /
    // setPassthroughEnabled — FX no longer forces audio-through.
}

void MidiToolkitProcessor::persistSharedUiSession()
{
#if MIDITOOLKIT_MIDI_FX
    // The instrument and the MIDI FX share library.xml. Writing passthrough
    // from this build would open the instrument in Through next time.
    return;
#endif
    SharedUiSession s;
    s.lastBrowserDir = lastBrowserDir;
    s.savedBrowserDirs = savedBrowserDirs;
    s.savedLibraries = savedLibraries;
    s.browseMode = juce::jlimit(0, 3, browseMode);
    s.starredFilter = starredFilter;
    s.includeSubdirs = includeSubdirs;
    s.browserSessionSearch = browserSessionSearch;
    s.selectedClipPath = selectedClipPath;
    s.activeSavedSearchIdx = activeSavedSearchIdx;
    s.browserResultPaths = browserResultPaths;
    s.columnVisibility = columnVisibility;
    s.nameColumnWidth = juce::jlimit(120, 2400, nameColumnWidth);
    s.browserPaneW = juce::jmax(0, browserPaneW);
    s.editorOpen = editorOpen;
    s.effectsOpen = effectsOpen;
    s.previewOpen = previewOpen;
    s.sidebarCollapsed = sidebarCollapsed;
    s.passthrough = kMidiFxBuild ? library_.uiSession.passthrough : passthrough;
    s.tweakDensity = tweaks().density.load();
    s.tweakSize = tweaks().size.load();
    s.tweakTextScalePct = tweaks().textScalePct.load();
    s.tweakAppearance = tweaks().appearance.load();
    s.tweakLightTheme = tweaks().lightTheme.load();
    s.tweakDarkTheme = tweaks().darkTheme.load();
    s.tweakShowTooltips = tweaks().showTooltips.load();
    s.tweakFontFamily = tweaks().fontFamily.load();
    s.tweakSurfaceStyle = tweaks().surfaceStyle.load();
    s.tweakAlternateRows = tweaks().alternateRows.load();
    s.tweakContrastPct = tweaks().contrastPct.load();
    s.tweakNoteLabels = tweaks().noteLabels.load();
    s.tweakCustomPrimary = tweaks().customPrimary.load();
    s.tweakCustomSecondary = tweaks().customSecondary.load();
    s.hasDefaultView = hasDefaultView;
    s.defEditorOpen = defEditorOpen;
    s.defEffectsOpen = defEffectsOpen;
    s.defPreviewOpen = defPreviewOpen;
    s.defSidebarCollapsed = defSidebarCollapsed;
    s.defPassthrough = defPassthrough;
    s.defColumns = defColumns;
    s.defNameColumnWidth = defNameColumnWidth;
    s.defWindowW = defWindowW;
    s.defWindowH = defWindowH;
    s.defTweakSize = defTweakSize;
    s.defTweakTextScalePct = defTweakTextScalePct;
    s.defTweakDensity = defTweakDensity;
    s.defTweakAppearance = defTweakAppearance;
    library_.putUiSession(s);
}

void MidiToolkitProcessor::syncLibraryFromMemory()
{
    // Union memory stars into the library (never replace — disk accrues).
    library_.mergeStarsFromDisk();
    for (const auto& s : starredFiles)
        if (s.isNotEmpty() && !library_.starredFiles.contains(s))
            library_.starredFiles.add(s);
    for (const auto& s : starredFolders)
        if (s.isNotEmpty() && !library_.starredFolders.contains(s))
            library_.starredFolders.add(s);
    library_.savedSearches = savedSearches;
    // Keep the shared workspace snapshot current whenever we flush the library.
    {
        SharedUiSession s;
        s.lastBrowserDir = lastBrowserDir;
        s.savedBrowserDirs = savedBrowserDirs;
        s.savedLibraries = savedLibraries;
        s.browseMode = juce::jlimit(0, 3, browseMode);
        s.starredFilter = starredFilter;
        s.includeSubdirs = includeSubdirs;
        s.browserSessionSearch = browserSessionSearch;
        s.selectedClipPath = selectedClipPath;
        s.activeSavedSearchIdx = activeSavedSearchIdx;
        s.browserResultPaths = browserResultPaths;
        s.columnVisibility = columnVisibility;
        s.nameColumnWidth = juce::jlimit(120, 2400, nameColumnWidth);
        s.browserPaneW = juce::jmax(0, browserPaneW);
        s.editorOpen = editorOpen;
        s.effectsOpen = effectsOpen;
        s.previewOpen = previewOpen;
        s.sidebarCollapsed = sidebarCollapsed;
        s.passthrough = kMidiFxBuild ? library_.uiSession.passthrough : passthrough;
        s.tweakDensity = tweaks().density.load();
        s.tweakSize = tweaks().size.load();
        s.tweakTextScalePct = tweaks().textScalePct.load();
        s.tweakAppearance = tweaks().appearance.load();
        s.tweakLightTheme = tweaks().lightTheme.load();
        s.tweakDarkTheme = tweaks().darkTheme.load();
        s.tweakShowTooltips = tweaks().showTooltips.load();
        s.tweakFontFamily = tweaks().fontFamily.load();
        s.tweakSurfaceStyle = tweaks().surfaceStyle.load();
        s.tweakAlternateRows = tweaks().alternateRows.load();
        s.tweakContrastPct = tweaks().contrastPct.load();
        s.tweakNoteLabels = tweaks().noteLabels.load();
        s.tweakCustomPrimary = tweaks().customPrimary.load();
        s.tweakCustomSecondary = tweaks().customSecondary.load();
        s.hasDefaultView = hasDefaultView;
        s.defEditorOpen = defEditorOpen;
        s.defEffectsOpen = defEffectsOpen;
        s.defPreviewOpen = defPreviewOpen;
        s.defSidebarCollapsed = defSidebarCollapsed;
        s.defPassthrough = defPassthrough;
        s.defColumns = defColumns;
        s.defNameColumnWidth = defNameColumnWidth;
        s.defWindowW = defWindowW;
        s.defWindowH = defWindowH;
        s.defTweakSize = defTweakSize;
        s.defTweakTextScalePct = defTweakTextScalePct;
        s.defTweakDensity = defTweakDensity;
        s.defTweakAppearance = defTweakAppearance;
        library_.uiSession = s;
        library_.hasUiSession = true;
    }
    library_.save();
    starredFiles = library_.starredFiles;
    starredFolders = library_.starredFolders;
}

void MidiToolkitProcessor::saveLibrary()
{
    syncLibraryFromMemory();
}

void MidiToolkitProcessor::toggleStarred(const juce::String& path)
{
    library_.toggleStarred(path);
    starredFiles = library_.starredFiles;
}

void MidiToolkitProcessor::toggleStarredFolder(const juce::String& path)
{
    library_.toggleStarredFolder(path);
    starredFolders = library_.starredFolders;
}

void MidiToolkitProcessor::addSavedSearch(const SavedSearchEntry& entry)
{
    library_.addSavedSearch(entry);
    savedSearches = library_.savedSearches;
}

void MidiToolkitProcessor::removeSavedSearch(int index)
{
    library_.removeSavedSearch(index);
    savedSearches = library_.savedSearches;
}

void MidiToolkitProcessor::updateSavedSearchResults(int index,
                                                    const juce::StringArray& resultPaths,
                                                    const juce::String& rootPath)
{
    if (!juce::isPositiveAndBelow(index, (int) savedSearches.size()))
        return;
    auto& entry = savedSearches[(size_t) index];
    entry.resultPaths = resultPaths;
    if (rootPath.isNotEmpty())
        entry.rootPath = rootPath;
    syncLibraryFromMemory();
}

void MidiToolkitProcessor::prepareToPlay(double sr, int)
{
    sampleRate_ = sr;
}

void MidiToolkitProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer& midi)
{
    // Silent instrument builds have no input. The Live FX VST3 keeps the input
    // so a keyboard's MIDI (and any audio) is not thrown away.
    if (getTotalNumInputChannels() <= 0)
        buffer.clear();

    if (auto* playHead = getPlayHead())
    {
        if (const auto posInfo = playHead->getPosition())
        {
            if (auto bpm = posInfo->getBpm(); bpm.hasValue())
                hostBpm.store(*bpm);
            if (auto ppq = posInfo->getPpqPosition(); ppq.hasValue())
                hostBeatPos.store(*ppq);
            hostPlaying.store(posInfo->getIsPlaying());

            const bool looping = posInfo->getIsLooping();
            if (looping)
            {
                if (auto lp = posInfo->getLoopPoints(); lp.hasValue()
                    && lp->ppqEnd > lp->ppqStart + 1.0e-6)
                {
                    hostLoopActive.store(true);
                    hostLoopPpqStart.store(lp->ppqStart);
                    hostLoopPpqEnd.store(lp->ppqEnd);
                }
                else
                    hostLoopActive.store(false);
            }
            else
                hostLoopActive.store(false);
        }
    }

    if (recordingActive.load())
    {
        double bpm = hostBpm.load();
        if (bpm <= 0.0)
            bpm = freeBpm.load();
        recorder.process(midi, buffer.getNumSamples(), sampleRate_, bpm);
        if (wasSounding_)
        {
            flushActiveNotes(midi, 0);
            wasSounding_ = false;
            lastBeatPos_ = -1.0;
        }
        if (recordMonitorFx.load())
            liveFx_.process(midi, sampleRate_, hostBpm.load(), hostBeatPos.load(),
                            buffer.getNumSamples(), true);
        return;
    }

    // One MIDI out, two exclusive modes:
    //   Passthrough on  → effect processor (transform input; no file/generator playback)
    //   Passthrough off → generate-only (file/generator preview out; ignore input)
    const bool pass = passthroughActive.load();
    juce::MidiBuffer flushEvents;
    if (liveFlushPending_.exchange(false))
        liveFx_.flush(flushEvents, 0);

    if (pass)
    {
        // Effect mode: stop any clip playback, process host MIDI only.
        if (wasSounding_)
        {
            flushActiveNotes(flushEvents, 0);
            wasSounding_ = false;
            lastBeatPos_ = -1.0;
        }
        liveFx_.process(midi, sampleRate_, hostBpm.load(), hostBeatPos.load(),
                        buffer.getNumSamples(), hostPlaying.load(),
                        /*allowGeneratorPlayback*/ false);
        for (const auto metadata : flushEvents)
            midi.addEvent(metadata.getMessage(), metadata.samplePosition);
        return;
    }

    // Generate-only: discard host MIDI input (do not mix with preview), but let
    // Pitch Input latch the incoming key first so the clip follows it.
    liveFx_.observePitchInput(midi);
    midi.clear();
    for (const auto metadata : flushEvents)
        midi.addEvent(metadata.getMessage(), metadata.samplePosition);

    const bool synced = syncToHost.load();
    const bool hostIsPlaying = hostPlaying.load();
    // Sync mode: DAW transport arms preview on play so host start/stop drives
    // the plugin without a separate Play click in the UI.
    if (synced && hostIsPlaying && !wasHostPlaying_)
        previewArmed.store(true);
    wasHostPlaying_ = hostIsPlaying;

    const bool sounding = previewArmed.load() && (!synced || hostIsPlaying);

    if (!sounding)
    {
        // Release held notes once on the playing → stopped transition; stay
        // silent afterwards so downstream instruments aren't spammed.
        if (wasSounding_)
            flushActiveNotes(midi, 0);
        wasSounding_ = false;
        lastBeatPos_ = -1.0;
        return;
    }
    wasSounding_ = true;

    // 2× lengthens the notes; the playhead still advances at host/free tempo.
    double bpm = synced ? hostBpm.load() : freeBpm.load();
    double beatPos = synced ? hostBeatPos.load() : freerunBeat.load();
    if (bpm <= 0.0) bpm = 120.0;

    const double secPerBeat = 60.0 / bpm;
    const double beatsPerSample = 1.0 / (sampleRate_ * secPerBeat);
    const int numSamples = buffer.getNumSamples();
    const double blockBeats = (double) numSamples * beatsPerSample;
    const double endBeat = beatPos + blockBeats;

    juce::MidiBuffer generated;

    // Only flush on unexpected seeks. Free-run stores a wrapped clock in
    // freerunBeat / lastBeatPos_, so loop wraps must not look like jumps.
    if (lastBeatPos_ >= 0.0 && std::abs(beatPos - lastBeatPos_) > beatsPerSample * 2.0)
        flushActiveNotes(generated, 0);

    // Pitch Input: transpose the clip to the latched incoming note (nearest direction).
    // Needs no Map to Root. Recording leaves notes alone (latch is off while recording).
    {
        const auto fxSnap = liveFx_.getState();
        previewInputShift_ = pitchInputDelta(liveFx_.pitchLatchMidi(), fxSnap.edit, fxSnap.sourceRoot);
    }

    bool previewMuted = true, previewHasClip = false, flushHeldNotes = false;
    MidiClip previewClip;
    {
        juce::ScopedLock pl(previewLock_);
        previewMuted = previewMuted_;
        previewHasClip = previewHasClip_;
        previewClip = previewClip_;
        flushHeldNotes = previewFlushPending_;
        previewFlushPending_ = false;
    }

    if (flushHeldNotes)
        flushActiveNotes(generated, 0);

    if (!previewMuted && previewHasClip && previewClip.lengthBeats > 0.0)
    {
        const double sessionLenBeats = (double) (juce::jmax(1, syncSessionBars.load()) * 4);
        const double clipLen = juce::jmax(0.25, previewClip.lengthBeats);

        // Piano-roll loop region in preview beats. Invalid → full clip.
        double loopStart = previewLoopStartBeat.load();
        double loopEnd = previewLoopEndBeat.load();
        if (loopEnd <= loopStart + 1.0e-9)
        {
            loopStart = 0.0;
            loopEnd = clipLen;
        }
        loopStart = juce::jlimit(0.0, clipLen, loopStart);
        loopEnd = juce::jlimit(loopStart + 0.25, clipLen, loopEnd);
        const double loopLen = loopEnd - loopStart;
        const bool customLoop = loopStart > 1.0e-9 || loopEnd < clipLen - 1.0e-9;

        auto wrapIntoLoop = [&](double pos) -> double
        {
            double local = pos;
            if (local < loopStart || local >= loopEnd)
                local = loopStart + std::fmod(std::max(0.0, local - loopStart), loopLen);
            else
                local = loopStart + std::fmod(local - loopStart, loopLen);
            if (local < loopStart) local += loopLen;
            if (local >= loopEnd) local = loopStart;
            return local;
        };

        auto renderLoopingBlock = [&](double pStart)
        {
            double pEnd = pStart + blockBeats;
            if (pEnd > loopEnd + 1.0e-12)
            {
                const double firstLen = loopEnd - pStart;
                const int firstSamples = juce::jlimit(1, numSamples,
                    (int) std::lround(firstLen / blockBeats * (double) numSamples));
                generatePreviewMidi(previewClip, pStart, loopEnd, generated, firstSamples, 0);
                const int boundarySample = juce::jmax(0, firstSamples - 1);
                if (customLoop)
                {
                    // Partial loop regions hard-cut hanging notes at the boundary.
                    flushActiveNotes(generated, boundarySample);
                }
                else
                {
                    // Full-clip wrap: release anything whose written end has arrived.
                    // A note that still has length left keeps going; its end is
                    // moved into the next pass so the empty bars after it stay silent
                    // without chopping a sustain that crosses the loop.
                    for (int ch = 0; ch < 16; ++ch)
                        for (int n = 0; n < 128; ++n)
                        {
                            if (!activeNotes_[ch][n]) continue;
                            if (activeNoteEnd_[ch][n] <= loopEnd + 1.0e-9)
                            {
                                generated.addEvent(juce::MidiMessage::noteOff(ch + 1, n), boundarySample);
                                activeNotes_[ch][n] = false;
                            }
                            else
                            {
                                activeNoteEnd_[ch][n] -= loopLen;
                            }
                        }
                }
                const double remain = pEnd - loopEnd;
                const int secondSamples = numSamples - firstSamples;
                if (secondSamples > 0 && remain > 1.0e-12)
                    generatePreviewMidi(previewClip, loopStart, loopStart + remain,
                                        generated, secondSamples, firstSamples);
            }
            else
            {
                generatePreviewMidi(previewClip, pStart, pEnd, generated, numSamples);
            }

            double next = pStart + blockBeats;
            if (next >= loopEnd)
                next = loopStart + std::fmod(next - loopStart, loopLen);
            return next;
        };

        if (!synced)
        {
            const double pStart = wrapIntoLoop(beatPos);
            const double next = renderLoopingBlock(pStart);
            freerunBeat.store(next);
            lastBeatPos_ = next;
        }
        else
        {
            // Map host (or session/host-loop) phase into the clip, then into
            // the piano-roll loop region so handles define the looping length.
            // 2× lengthens the notes — phase follows host/free tempo.
            double phase = beatPos;
            if (hostLoopActive.load())
            {
                const double ls = hostLoopPpqStart.load();
                const double le = hostLoopPpqEnd.load();
                const double hostLoopLen = le - ls;
                if (hostLoopLen > 1.0e-6 && beatPos + 1.0e-9 >= ls)
                    phase = ls + std::fmod(beatPos - ls, hostLoopLen);
                else if (sessionLenBeats > 1.0e-9)
                {
                    phase = std::fmod(beatPos, sessionLenBeats);
                    if (phase < 0.0) phase += sessionLenBeats;
                }
            }
            else if (sessionLenBeats > 1.0e-9)
            {
                phase = std::fmod(beatPos, sessionLenBeats);
                if (phase < 0.0) phase += sessionLenBeats;
            }

            const double pStart = wrapIntoLoop(phase);
            renderLoopingBlock(pStart);
            lastBeatPos_ = endBeat;
        }
    }
    else if (synced)
    {
        lastBeatPos_ = endBeat;
    }

    for (const auto metadata : generated)
        midi.addEvent(metadata.getMessage(), metadata.samplePosition);
}

namespace {

// Cheap content fingerprint so a changed preview (new file, transposed notes,
// new groove timing) releases anything still sounding from the old one.
juce::uint64 previewFingerprint(const MidiClip& clip)
{
    juce::uint64 h = (juce::uint64) clip.notes.size() * 1099511628211ULL;
    for (const auto& n : clip.notes)
    {
        h = h * 1099511628211ULL
            ^ ((juce::uint64) n.noteNumber << 48)
            ^ ((juce::uint64) n.velocity << 40)
            ^ ((juce::uint64) juce::jmax<juce::int64>(0, (juce::int64) std::llround(n.startBeat * 960.0)))
            ^ ((juce::uint64) juce::jmax<juce::int64>(0, (juce::int64) std::llround(n.lengthBeats * 960.0)) << 20);
    }
    return h;
}

} // namespace

void MidiToolkitProcessor::setPreviewState(const MidiClip& clip, bool hasClip, bool muted, bool soloed,
                                           bool softUpdate)
{
    const auto fp = previewFingerprint(clip);
    juce::ScopedLock sl(previewLock_);
    // Hard updates (new file / clear) release held notes. Soft updates keep
    // sounding notes alive so slider drags don't click on every tick.
    if (!softUpdate && previewHasClip_ && (fp != previewFingerprint_ || !hasClip))
        previewFlushPending_ = true;
    else if (!hasClip && previewHasClip_)
        previewFlushPending_ = true;
    previewFingerprint_ = fp;
    previewClip_ = clip;
    previewHasClip_ = hasClip;
    previewMuted_ = muted;
    juce::ignoreUnused(soloed);
}

void MidiToolkitProcessor::setLiveFxState(const LiveFxState& state)
{
    liveFx_.setState(state);
}

void MidiToolkitProcessor::mirrorHostParamsFromClipState()
{
    GrooveParams groove;
    ClipEdit edit;
    if (selectedClipPath.isNotEmpty())
    {
        if (const auto it = clipGrooves.find(selectedClipPath); it != clipGrooves.end())
            groove = it->second;
        if (const auto it = clipEdits.find(selectedClipPath); it != clipEdits.end())
            edit = it->second;
    }
    hostParams_.pushFrom(groove, edit, bpmMultiplier.load(), false);
}

void MidiToolkitProcessor::handleAsyncUpdate()
{
    // Message thread: the host moved one or more parameters (audio or UI thread).
    const auto dirty = hostParams_.takeDirty();

    if (dirty.browserIndex)
    {
        const int position = hostParams_.browserIndex();
        if (onHostBrowserIndex)
            onHostBrowserIndex(position);
        else
            pendingBrowserIndex.store(position);
    }

    if (dirty.bindings.empty())
        return;
    if (onHostParamsChanged)
        onHostParamsChanged(dirty.bindings);   // editor routes through the inspector handlers
    else
        applyHostParamsHeadless(dirty.bindings);
}

void MidiToolkitProcessor::applyHostParamsHeadless(const std::vector<int>& bindings)
{
    // Same snapshot the editor publishes (pushLiveFxToProcessor). Without an editor
    // the parameters are the live truth (they mirror the clip state on load / edit),
    // so lay every value over the last snapshot's non-parameter fields, then re-apply
    // the ones the host just moved so they win (generator exclusivity, articulation).
    auto snap = liveFx_.getState();
    double mult = bpmMultiplier.load();
    std::vector<int> all((size_t) hostParams_.numBindings());
    for (int i = 0; i < (int) all.size(); ++i)
        all[(size_t) i] = i;
    hostParams_.applyBindings(all, snap.groove, snap.edit, mult);
    const auto applied = hostParams_.applyBindings(bindings, snap.groove, snap.edit, mult);
    if (!applied.any())
        return;

    if (applied.tempo)
        bpmMultiplier.store(mult);
    snap.bpmMultiplier = mult;
    liveFx_.setState(snap);

    // Keep the per-clip XML source in step so the editor (and host save) see it.
    if (selectedClipPath.isNotEmpty())
    {
        if (applied.groove)
            clipGrooves[selectedClipPath] = snap.groove;
        if (applied.edit)
            clipEdits[selectedClipPath] = snap.edit;
    }

    // Exclusive generators, articulation knobs, etc. may have moved other parameters.
    hostParams_.pushFrom(snap.groove, snap.edit, mult, false);
}

void MidiToolkitProcessor::setRecordingEnabled(bool enabled)
{
    if (enabled)
    {
        requestNoteFlush();
        recorder.start();
        recordingActive.store(true);
    }
    else
    {
        recorder.stop();
        recordingActive.store(false);
    }
    auto snap = liveFx_.getState();
    snap.recording = enabled;
    liveFx_.setState(snap);
}

void MidiToolkitProcessor::setPassthroughEnabled(bool enabled)
{
    const bool was = passthroughActive.load();
    passthrough = enabled;
    passthroughActive.store(enabled);
    if (was != enabled)
    {
        // Leaving either mode: release whatever that path was holding.
        requestNoteFlush();
        if (!enabled)
            liveFlushPending_.store(true); // leave effect mode → flush live holds
        else
        {
            juce::ScopedLock sl(previewLock_);
            previewFlushPending_ = true; // leave generate mode → flush clip notes
        }
    }
}

void MidiToolkitProcessor::generatePreviewMidi(const MidiClip& clip, double startBeat, double endBeat,
                                               juce::MidiBuffer& output, int numSamples,
                                               int sampleOffsetBase)
{
    const double clipLen = std::max(0.25, clip.lengthBeats);
    const double blockLen = endBeat - startBeat;
    if (blockLen <= 0.0) return;

    // includeEnd keeps a note-off that lands on the block end (last sample).
    // Dropping it used to leave the note held through later empty bars, and
    // through the next loop whenever the playhead wrapped away from that time.
    auto emitAt = [&](double globalBeat, const juce::MidiMessage& msg, bool includeEnd = false)
    {
        if (globalBeat < startBeat) return;
        if (includeEnd)
        {
            if (globalBeat > endBeat + 1.0e-12) return;
        }
        else if (globalBeat >= endBeat)
        {
            return;
        }
        const double fraction = (globalBeat - startBeat) / blockLen;
        const int sampleOffset = sampleOffsetBase
            + juce::jlimit(0, numSamples - 1, (int) (fraction * (double) numSamples));
        output.addEvent(msg, sampleOffset);
    };

    // Sustain / other clip automation (CC), looped with the clip.
    for (const auto& entry : clip.automation)
    {
        const int cc = entry.first;
        for (const auto& pt : entry.second)
        {
            const int kMin = juce::jmax(0, (int) std::floor((startBeat - pt.beat) / clipLen));
            const int kMax = (int) std::ceil((endBeat - pt.beat) / clipLen);
            for (int k = kMin; k <= kMax; ++k)
            {
                const double globalBeat = (double) k * clipLen + pt.beat;
                emitAt(globalBeat,
                       juce::MidiMessage::controllerEvent(1, cc, juce::jlimit(0, 127, pt.value)));
            }
        }
    }

    for (const auto& note : clip.notes)
    {
        double noteStart = note.startBeat - clip.clipStartOffset;
        if (noteStart < 0.0) noteStart += clipLen;
        const double noteEnd = noteStart + note.lengthBeats;

        const int kMin = juce::jmax(0, (int) std::floor((startBeat - noteEnd) / clipLen) + 1);
        const int kMax = (int) std::ceil((endBeat - noteStart) / clipLen);
        for (int k = kMin; k <= kMax; ++k)
        {
            const double globalStart = (double) k * clipLen + noteStart;
            const double globalEnd = (double) k * clipLen + noteEnd;
            if (globalEnd <= startBeat || globalStart >= endBeat) continue;

            // Pitch Input shift is latched per note-on so a key change mid-note still
            // releases the pitch that actually sounded. Drums are never transposed.
            const int chIdx = juce::jlimit(1, 16, note.channel) - 1;
            const int basePitch = juce::jlimit(0, 127, note.noteNumber + clip.rootNoteOffset);
            if (globalStart >= startBeat && globalStart < endBeat)
            {
                const int shift = note.channel == 10 ? 0 : previewInputShift_;
                previewNoteShift_[chIdx][basePitch] = (juce::int8) shift;
                const int pitch = juce::jlimit(0, 127, basePitch + shift);
                emitAt(globalStart,
                       juce::MidiMessage::noteOn(note.channel, pitch, (juce::uint8) note.velocity));
                activeNotes_[chIdx][pitch] = true;
                // Clip-local end (not k * length). A tail past the loop is
                // rebased onto the next pass when the playhead wraps.
                activeNoteEnd_[chIdx][pitch] = noteEnd;
            }
            // The off belongs to the block that ends at this time, so it is
            // not also fired at the first sample of the next block.
            if (globalEnd > startBeat && globalEnd <= endBeat + 1.0e-12)
            {
                const int pitch = juce::jlimit(0, 127, basePitch + previewNoteShift_[chIdx][basePitch]);
                emitAt(globalEnd, juce::MidiMessage::noteOff(note.channel, pitch), true);
                activeNotes_[chIdx][pitch] = false;
            }
        }
    }

    // Tails that crossed the loop were rebased into this pass. Release them
    // when their new end falls in this block.
    for (int ch = 0; ch < 16; ++ch)
        for (int n = 0; n < 128; ++n)
            if (activeNotes_[ch][n]
                && activeNoteEnd_[ch][n] > startBeat
                && activeNoteEnd_[ch][n] <= endBeat + 1.0e-12)
            {
                emitAt(activeNoteEnd_[ch][n], juce::MidiMessage::noteOff(ch + 1, n), true);
                activeNotes_[ch][n] = false;
            }
}

void MidiToolkitProcessor::flushActiveNotes(juce::MidiBuffer& output, int samplePosition)
{
    // Explicit note-offs for every held note (some instruments ignore CC123),
    // then all-notes-off + sustain-off as belt and braces on every channel.
    for (int ch = 0; ch < 16; ++ch)
    {
        for (int n = 0; n < 128; ++n)
            if (activeNotes_[ch][n])
            {
                output.addEvent(juce::MidiMessage::noteOff(ch + 1, n), samplePosition);
                activeNotes_[ch][n] = false;
            }
        output.addEvent(juce::MidiMessage::controllerEvent(ch + 1, 64, 0), samplePosition);  // sustain off
        output.addEvent(juce::MidiMessage::controllerEvent(ch + 1, 123, 0), samplePosition); // all notes off
        output.addEvent(juce::MidiMessage::allNotesOff(ch + 1), samplePosition);
    }
}

void MidiToolkitProcessor::addSavedBrowserDir(const juce::String& path)
{
    SavedLibraryFolder folder;
    folder.path = path;
    saveLibraryFolder(folder, false);
}

void MidiToolkitProcessor::saveLibraryFolder(const SavedLibraryFolder& incoming, bool replaceDetails)
{
    const juce::File dir(incoming.path);
    if (!dir.isDirectory()) return;
    const auto fullPath = dir.getFullPathName();

    SavedLibraryFolder kept;
    bool had = false;
    for (const auto& folder : savedLibraries)
        if (folder.path == fullPath)
        {
            kept = folder;
            had = true;
            break;
        }

    SavedLibraryFolder next = incoming;
    next.path = fullPath;
    if (had && !replaceDetails)
    {
        next.scanSubdirs = kept.scanSubdirs;
        next.filter = kept.filter;
    }

    if (had && replaceDetails)
    {
        for (auto& folder : savedLibraries)
            if (folder.path == fullPath)
            {
                folder = next;
                break;
            }
    }
    else
    {
        savedLibraries.erase(std::remove_if(savedLibraries.begin(), savedLibraries.end(),
                                             [&](const SavedLibraryFolder& folder)
                                             { return folder.path == fullPath; }),
                             savedLibraries.end());
        savedLibraries.insert(savedLibraries.begin(), next);
    }
    while ((int) savedLibraries.size() > 24)
        savedLibraries.pop_back();

    savedBrowserDirs.clear();
    for (const auto& folder : savedLibraries)
        savedBrowserDirs.add(folder.path);
    persistSharedUiSession();
}

void MidiToolkitProcessor::removeSavedBrowserDir(const juce::String& path)
{
    const auto full = juce::File(path).getFullPathName();
    savedBrowserDirs.removeString(path);
    if (full != path)
        savedBrowserDirs.removeString(full);
    savedLibraries.erase(std::remove_if(savedLibraries.begin(), savedLibraries.end(),
                                         [&](const SavedLibraryFolder& folder)
                                         { return folder.path == path || folder.path == full; }),
                         savedLibraries.end());
    persistSharedUiSession();
}

const SavedLibraryFolder* MidiToolkitProcessor::libraryFolderFor(const juce::String& path) const
{
    const auto full = juce::File(path).getFullPathName();
    for (const auto& folder : savedLibraries)
        if (folder.path == path || folder.path == full)
            return &folder;
    return nullptr;
}

void MidiToolkitProcessor::getStateInformation(juce::MemoryBlock& dest)
{
    juce::XmlElement xml("MidiToolkitState");
    xml.setAttribute("version", 5);
    xml.setAttribute("tweakDensity", tweaks().density.load());
    xml.setAttribute("tweakSize", tweaks().size.load());
    xml.setAttribute("tweakTextScalePct", tweaks().textScalePct.load());
    xml.setAttribute("tweakTextScaleV2", 1);
    xml.setAttribute("themeCatalog", 2);
    xml.setAttribute("tweakAppearance", tweaks().appearance.load());
    xml.setAttribute("tweakLightTheme", tweaks().lightTheme.load());
    xml.setAttribute("tweakDarkTheme", tweaks().darkTheme.load());
    xml.setAttribute("tweakShowTooltips", tweaks().showTooltips.load());
    xml.setAttribute("tweakFontFamily", tweaks().fontFamily.load());
    xml.setAttribute("tweakSurfaceStyle", tweaks().surfaceStyle.load());
    xml.setAttribute("tweakAlternateRows", tweaks().alternateRows.load());
    xml.setAttribute("tweakContrastPct", tweaks().contrastPct.load());
    xml.setAttribute("tweakNoteLabels", tweaks().noteLabels.load());
    xml.setAttribute("tweakCustomPrimary", juce::String::toHexString((juce::int64) tweaks().customPrimary.load()));
    xml.setAttribute("tweakCustomSecondary", juce::String::toHexString((juce::int64) tweaks().customSecondary.load()));
    xml.setAttribute("syncSessionBars", syncSessionBars.load());
    xml.setAttribute("lastBrowserDir", lastBrowserDir);
    xml.setAttribute("trimEmptyMeasuresPreview", trimEmptyMeasuresPreview ? 1 : 0);
    xml.setAttribute("syncToHost", syncToHost.load() ? 1 : 0);
    xml.setAttribute("freeBpm", freeBpm.load());
    xml.setAttribute("bpmMultiplier", bpmMultiplier.load());
    xml.setAttribute("editorOpen", editorOpen ? 1 : 0);
    xml.setAttribute("effectsOpen", effectsOpen ? 1 : 0);
    xml.setAttribute("previewOpen", previewOpen ? 1 : 0);
    xml.setAttribute("sidebarCollapsed", sidebarCollapsed ? 1 : 0);
    xml.setAttribute("passthrough", passthrough ? 1 : 0);
    xml.setAttribute("browseMode", browseMode);
    xml.setAttribute("starredFilter", starredFilter ? 1 : 0);
    xml.setAttribute("includeSubdirs", includeSubdirs ? 1 : 0);
    xml.setAttribute("selectedClipPath", selectedClipPath);
    xml.setAttribute("activeSavedSearchIdx", activeSavedSearchIdx);
    {
        auto* session = xml.createNewChildElement("BrowserSession");
        LibraryStore::browserSearchToXml(*session, browserSessionSearch);
        for (const auto& path : browserResultPaths)
        {
            if (path.isEmpty()) continue;
            auto* child = session->createNewChildElement("Result");
            child->setAttribute("path", path);
        }
    }
    xml.setAttribute("colKey", columnVisibility.key ? 1 : 0);
    xml.setAttribute("colTempo", columnVisibility.tempo ? 1 : 0);
    xml.setAttribute("colBars", columnVisibility.bars ? 1 : 0);
    xml.setAttribute("colKind", columnVisibility.kind ? 1 : 0);
    xml.setAttribute("colComplexity", columnVisibility.complexity ? 1 : 0);
    xml.setAttribute("colDifNotes", columnVisibility.difNotes ? 1 : 0);
    xml.setAttribute("colTimeSig", columnVisibility.timeSig ? 1 : 0);
    xml.setAttribute("colNotes", columnVisibility.notes ? 1 : 0);
    xml.setAttribute("nameColumnWidth", nameColumnWidth);
    syncLockFlagsFromSections();
    xml.setAttribute("sectionLocks", (int) sectionLocks);
    xml.setAttribute("toolkitOrder", toolkitSectionOrder);
    xml.setAttribute("editLock", editLock ? 1 : 0);
    xml.setAttribute("effectsLock", effectsLock ? 1 : 0);
    xml.setAttribute("lockAutoTrim", lockAutoTrim ? 1 : 0);
    xml.setAttribute("lockOctaveAbs", 1);
    xml.setAttribute("lockOctave", lockedEdit.octave);
    xml.setAttribute("lockPitchShift", lockedEdit.pitchShift);
    xml.setAttribute("lockPitchInput", lockedEdit.pitchInput ? 1 : 0);
    xml.setAttribute("lockOctaveRange", lockedEdit.octaveRange);
    xml.setAttribute("lockOutsideRange", (int) lockedEdit.outsideRange);
    xml.setAttribute("lockPitchMin", lockedEdit.pitchMin);
    xml.setAttribute("lockPitchMax", lockedEdit.pitchMax);
    xml.setAttribute("lockExtendMult", lockedEdit.extendMult);
    xml.setAttribute("lockReverse", lockedEdit.reverse ? 1 : 0);
    xml.setAttribute("lockInvert", lockedEdit.invert ? 1 : 0);
    xml.setAttribute("lockSelectedNotesOnly", lockedEdit.selectedNotesOnly ? 1 : 0);
    xml.setAttribute("lockFitScale", lockedEdit.fitScale ? 1 : 0);
    xml.setAttribute("lockMapToRoot", lockedEdit.mapToRoot ? 1 : 0);
    xml.setAttribute("lockRoot", lockedEdit.root);
    xml.setAttribute("lockMode", (int) lockedEdit.mode);
    xml.setAttribute("lockNoteFilterMask", (int) lockedEdit.noteFilterMask);
    xml.setAttribute("lockNoteFilterType", (int) lockedEdit.noteFilterType);
    xml.setAttribute("lockDrumMap", lockedEdit.drumMap ? 1 : 0);
    xml.setAttribute("lockSwing", lockedGroove.swing);
    xml.setAttribute("lockPocket", lockedGroove.pocket);
    xml.setAttribute("lockHumanize", lockedGroove.humanize);
    xml.setAttribute("lockDynamics", lockedGroove.dynamics);
    xml.setAttribute("lockLength", lockedGroove.length);
    xml.setAttribute("lockIntensity", lockedGroove.intensity);
    xml.setAttribute("lockSwingGrid", lockedGroove.swingGridIndex);
    xml.setAttribute("lockQuantizeGrid", lockedGroove.quantizeGridIndex);
    xml.setAttribute("lockQuantizeStrength", lockedGroove.quantizeStrength);
    xml.setAttribute("lockArticulation", lockedGroove.articulationIndex);
    xml.setAttribute("lockArticulationV", 1);
    xml.setAttribute("lockArticulationStrength", lockedGroove.articulationStrength);
    xml.setAttribute("lockSustainPedal", lockedGroove.sustainPedalMode);
    xml.setAttribute("lockComplexityTarget", lockedGroove.complexityTarget);
    xml.setAttribute("lockDelayTime", lockedGroove.delayTimeIndex);
    xml.setAttribute("lockDelayAmount", lockedGroove.delayAmount);
    xml.setAttribute("lockDelayFeedback", lockedGroove.delayFeedback);
    xml.setAttribute("lockArpOn", lockedGroove.arpEnabled ? 1 : 0);
    xml.setAttribute("lockArpInput", lockedGroove.arpInput ? 1 : 0);
    xml.setAttribute("lockArpDirection", lockedGroove.arpDirectionIndex);
    xml.setAttribute("lockArpShape", lockedGroove.arpShapeIndex);
    xml.setAttribute("lockArpRate", lockedGroove.arpRateIndex);
    xml.setAttribute("lockArpGate", lockedGroove.arpGate);
    xml.setAttribute("lockArpOctaves", lockedGroove.arpOctaves);
    xml.setAttribute("lockArpDensity", lockedGroove.arpDensity);
    xml.setAttribute("lockArpIntensity", lockedGroove.arpIntensity);
    xml.setAttribute("lockArpDynamics", lockedGroove.arpDynamics);
    xml.setAttribute("lockArpLength", lockedGroove.arpLengthIndex);
    xml.setAttribute("lockArpForm", lockedGroove.arpFormIndex);
    xml.setAttribute("lockArpStyle", lockedGroove.arpStyleIndex);
    xml.setAttribute("lockArpGenre", lockedGroove.arpGenreIndex);
    xml.setAttribute("lockArpMotion", lockedGroove.arpMotionIndex);
    xml.setAttribute("lockArpVar", lockedGroove.arpVariation);
    xml.setAttribute("lockArpNonce", lockedGroove.arpNonce);
    xml.setAttribute("lockMelodyOn", lockedGroove.melodyEnabled ? 1 : 0);
    xml.setAttribute("lockMelodyInput", lockedGroove.melodyInput ? 1 : 0);
    xml.setAttribute("lockMelodyNonce", lockedGroove.melodyNonce);
    xml.setAttribute("lockMelodyStyle", lockedGroove.melodyStyleIndex);
    xml.setAttribute("lockMelodyGenre", lockedGroove.melodyGenreIndex);
    xml.setAttribute("lockMelodyType", lockedGroove.melodyTypeIndex);
    xml.setAttribute("lockMelodyContour", lockedGroove.melodyContourIndex);
    xml.setAttribute("lockMelodySpeed", lockedGroove.melodySpeedIndex);
    xml.setAttribute("lockMelodyDensity", lockedGroove.melodyDensity);
    xml.setAttribute("lockMelodyPhrase", lockedGroove.melodyPhraseIndex);
    xml.setAttribute("lockMelodyLength", lockedGroove.melodyLengthIndex);
    xml.setAttribute("lockMelodyForm", lockedGroove.melodyFormIndex);
    xml.setAttribute("lockMelodyVar", lockedGroove.melodyVariation);
    xml.setAttribute("lockChordsOn", lockedGroove.chordsEnabled ? 1 : 0);
    xml.setAttribute("lockChordsInput", lockedGroove.chordsInput ? 1 : 0);
    xml.setAttribute("lockChordVoicing", lockedGroove.chordVoicingIndex);
    xml.setAttribute("lockChordColor", lockedGroove.chordColorIndex);
    xml.setAttribute("lockChordGenre", lockedGroove.chordGenreIndex);
    xml.setAttribute("lockChordRhythm", lockedGroove.chordRhythmIndex);
    xml.setAttribute("lockChordType", lockedGroove.chordTypeIndex);
    xml.setAttribute("lockChordSpeed", lockedGroove.chordSpeedIndex);
    xml.setAttribute("lockChordDensity", lockedGroove.chordDensity);
    xml.setAttribute("lockChordMotion", lockedGroove.chordMotionIndex);
    xml.setAttribute("lockChordLength", lockedGroove.chordLengthIndex);
    xml.setAttribute("lockChordForm", lockedGroove.chordFormIndex);
    xml.setAttribute("lockChordVar", lockedGroove.chordVariation);
    xml.setAttribute("lockChordNonce", lockedGroove.chordNonce);
    xml.setAttribute("lockBassOn", lockedGroove.bassEnabled ? 1 : 0);
    xml.setAttribute("lockBassInput", lockedGroove.bassInput ? 1 : 0);
    xml.setAttribute("lockBassMotion", lockedGroove.bassMotionIndex);
    xml.setAttribute("lockBassType", lockedGroove.bassTypeIndex);
    xml.setAttribute("lockBassStyle", lockedGroove.bassStyleIndex);
    xml.setAttribute("lockBassGenre", lockedGroove.bassGenreIndex);
    xml.setAttribute("lockBassSpeed", lockedGroove.bassSpeedIndex);
    xml.setAttribute("lockBassDensity", lockedGroove.bassDensity);
    xml.setAttribute("lockBassLength", lockedGroove.bassLengthIndex);
    xml.setAttribute("lockBassForm", lockedGroove.bassFormIndex);
    xml.setAttribute("lockBassVar", lockedGroove.bassVariation);
    xml.setAttribute("lockBassNonce", lockedGroove.bassNonce);
    xml.setAttribute("lockDrumsOn", lockedGroove.drumsEnabled ? 1 : 0);
    xml.setAttribute("lockDrumStyle", lockedGroove.drumStyleIndex);
    xml.setAttribute("lockDrumSpeed", lockedGroove.drumSpeedIndex);
    xml.setAttribute("lockDrumDensity", lockedGroove.drumDensity);
    xml.setAttribute("lockDrumFill", lockedGroove.drumFill);
    xml.setAttribute("lockDrumLength", lockedGroove.drumLengthIndex);
    xml.setAttribute("lockDrumForm", lockedGroove.drumFormIndex);
    xml.setAttribute("lockDrumVar", lockedGroove.drumVariation);
    xml.setAttribute("lockDrumNonce", lockedGroove.drumNonce);
    xml.setAttribute("lockStrumDir", lockedGroove.strumDirectionIndex);
    xml.setAttribute("lockStrumSpeed", lockedGroove.strumSpeed);
    xml.setAttribute("lockStrumAmount", lockedGroove.strumAmount);
    xml.setAttribute("lockVelRangeLo", lockedGroove.velocityRangeLo);
    xml.setAttribute("lockVelRangeHi", lockedGroove.velocityRangeHi);
    xml.setAttribute("lockVariation", lockedGroove.variationIndex);
    xml.setAttribute("lockRevoice", lockedGroove.revoice);
    if (!savedLibraries.empty())
    {
        for (const auto& folder : savedLibraries)
        {
            if (folder.path.isEmpty()) continue;
            auto* child = xml.createNewChildElement("SavedFolder");
            LibraryStore::savedLibraryToXml(*child, folder);
        }
    }
    else
    {
        for (const auto& folder : savedBrowserDirs)
        {
            if (folder.isNotEmpty())
            {
                auto* child = xml.createNewChildElement("SavedFolder");
                child->setAttribute("path", folder);
            }
        }
    }
    for (const auto& star : starredFiles)
    {
        if (star.isNotEmpty())
        {
            auto* child = xml.createNewChildElement("StarredFile");
            child->setAttribute("path", star);
        }
    }
    for (const auto& ss : savedSearches)
    {
        if (ss.name.isEmpty()) continue;
        auto* child = xml.createNewChildElement("SavedSearch");
        child->setAttribute("name", ss.name);
        if (ss.rootPath.isNotEmpty())
            child->setAttribute("root", ss.rootPath);
        LibraryStore::browserSearchToXml(*child, ss.search);
        for (const auto& p : ss.resultPaths)
        {
            if (p.isEmpty()) continue;
            auto* pathEl = child->createNewChildElement("Path");
            pathEl->setAttribute("value", p);
        }
    }

    for (const auto& [path, edit] : clipEdits)
    {
        if (path.isEmpty() || editIsClean(edit))
            continue;
        auto* e = xml.createNewChildElement("ClipEdit");
        e->setAttribute("path", path);
        e->setAttribute("octaveAbs", 1);
        e->setAttribute("octave", edit.octave);
        e->setAttribute("pitchShift", edit.pitchShift);
        e->setAttribute("pitchInput", edit.pitchInput ? 1 : 0);
        e->setAttribute("octaveRange", edit.octaveRange);
        e->setAttribute("outsideRange", (int) edit.outsideRange);
        e->setAttribute("pitchMin", edit.pitchMin);
        e->setAttribute("pitchMax", edit.pitchMax);
        e->setAttribute("extendMult", edit.extendMult);
        e->setAttribute("reverse", edit.reverse ? 1 : 0);
        e->setAttribute("invert", edit.invert ? 1 : 0);
        e->setAttribute("selectedNotesOnly", edit.selectedNotesOnly ? 1 : 0);
        e->setAttribute("fitScale", edit.fitScale ? 1 : 0);
        e->setAttribute("mapToRoot", edit.mapToRoot ? 1 : 0);
        e->setAttribute("root", edit.root);
        e->setAttribute("mode", (int) edit.mode);
        e->setAttribute("noteFilterMask", (int) edit.noteFilterMask);
        e->setAttribute("noteFilterType", (int) edit.noteFilterType);
        e->setAttribute("drumMap", edit.drumMap ? 1 : 0);
        if (!edit.removedBars.empty())
        {
            juce::StringArray parts;
            for (int b : edit.removedBars)
                parts.add(juce::String(b));
            e->setAttribute("removedBars", parts.joinIntoString(","));
            if (!edit.trimScope.empty())
            {
                juce::StringArray ids;
                for (int id : edit.trimScope)
                    ids.add(juce::String(id));
                e->setAttribute("trimScope", ids.joinIntoString(","));
            }
        }
        else if (edit.legacyTrimLead > 0 || edit.legacyTrimTail > 0)
        {
            e->setAttribute("trimLead", edit.legacyTrimLead);
            e->setAttribute("trimTail", edit.legacyTrimTail);
        }
        for (const auto& [id, mv] : edit.moves)
        {
            if (mv.dPitch == 0 && mv.dStep == 0 && mv.dLen == 0.0) continue;
            auto* m = e->createNewChildElement("Move");
            m->setAttribute("id", id);
            m->setAttribute("dPitch", mv.dPitch);
            m->setAttribute("dStep", mv.dStep);
            if (mv.dLen != 0.0)
                m->setAttribute("dLen", mv.dLen);
        }
        for (const auto& [id, vel] : edit.velocities)
        {
            auto* v = e->createNewChildElement("Vel");
            v->setAttribute("id", id);
            v->setAttribute("v", vel);
        }
        for (int id : edit.deleted)
        {
            auto* d = e->createNewChildElement("Del");
            d->setAttribute("id", id);
        }
    }
    for (const auto& [path, k] : clipGrooves)
    {
        if (path.isEmpty() || k.isDefault())
            continue;
        auto* e = xml.createNewChildElement("ClipGroove");
        e->setAttribute("path", path);
        e->setAttribute("swing", k.swing);
        e->setAttribute("pocket", k.pocket);
        e->setAttribute("humanize", k.humanize);
        e->setAttribute("dynamics", k.dynamics);
        e->setAttribute("length", k.length);
        e->setAttribute("intensity", k.intensity);
        e->setAttribute("swingBase", (int) k.swingBase);
        e->setAttribute("swingGrid", k.swingGridIndex);
        e->setAttribute("quantizeGrid", k.quantizeGridIndex);
        e->setAttribute("quantizeStrength", k.quantizeStrength);
        e->setAttribute("articulation", k.articulationIndex);
        e->setAttribute("articulationV", 1);
        e->setAttribute("articulationStrength", k.articulationStrength);
        e->setAttribute("sustainPedal", k.sustainPedalMode);
        e->setAttribute("complexityTarget", k.complexityTarget);
        e->setAttribute("delayTime", k.delayTimeIndex);
        e->setAttribute("delayAmount", k.delayAmount);
        e->setAttribute("delayFeedback", k.delayFeedback);
        e->setAttribute("arpOn", k.arpEnabled ? 1 : 0);
        e->setAttribute("arpInput", k.arpInput ? 1 : 0);
        e->setAttribute("arpDirection", k.arpDirectionIndex);
        e->setAttribute("arpShape", k.arpShapeIndex);
        e->setAttribute("arpRate", k.arpRateIndex);
        e->setAttribute("arpGate", k.arpGate);
        e->setAttribute("arpOctaves", k.arpOctaves);
        e->setAttribute("arpDensity", k.arpDensity);
        e->setAttribute("arpIntensity", k.arpIntensity);
        e->setAttribute("arpDynamics", k.arpDynamics);
        e->setAttribute("arpLength", k.arpLengthIndex);
        e->setAttribute("arpForm", k.arpFormIndex);
        e->setAttribute("arpStyle", k.arpStyleIndex);
        e->setAttribute("arpGenre", k.arpGenreIndex);
        e->setAttribute("arpMotion", k.arpMotionIndex);
        e->setAttribute("arpVar", k.arpVariation);
        e->setAttribute("arpNonce", k.arpNonce);
        e->setAttribute("melodyOn", k.melodyEnabled ? 1 : 0);
        e->setAttribute("melodyInput", k.melodyInput ? 1 : 0);
        e->setAttribute("melodyStyle", k.melodyStyleIndex);
        e->setAttribute("melodyGenre", k.melodyGenreIndex);
        e->setAttribute("melodyType", k.melodyTypeIndex);
        e->setAttribute("melodyContour", k.melodyContourIndex);
        e->setAttribute("melodySpeed", k.melodySpeedIndex);
        e->setAttribute("melodyDensity", k.melodyDensity);
        e->setAttribute("melodyPhrase", k.melodyPhraseIndex);
        e->setAttribute("melodyLength", k.melodyLengthIndex);
        e->setAttribute("melodyForm", k.melodyFormIndex);
        e->setAttribute("melodyVar", k.melodyVariation);
        e->setAttribute("melodyNonce", k.melodyNonce);
        e->setAttribute("chordsOn", k.chordsEnabled ? 1 : 0);
        e->setAttribute("chordsInput", k.chordsInput ? 1 : 0);
        e->setAttribute("chordVoicing", k.chordVoicingIndex);
        e->setAttribute("chordColor", k.chordColorIndex);
        e->setAttribute("chordGenre", k.chordGenreIndex);
        e->setAttribute("chordRhythm", k.chordRhythmIndex);
        e->setAttribute("chordType", k.chordTypeIndex);
        e->setAttribute("chordSpeed", k.chordSpeedIndex);
        e->setAttribute("chordDensity", k.chordDensity);
        e->setAttribute("chordMotion", k.chordMotionIndex);
        e->setAttribute("chordLength", k.chordLengthIndex);
        e->setAttribute("chordForm", k.chordFormIndex);
        e->setAttribute("chordVar", k.chordVariation);
        e->setAttribute("chordNonce", k.chordNonce);
        e->setAttribute("bassOn", k.bassEnabled ? 1 : 0);
        e->setAttribute("bassInput", k.bassInput ? 1 : 0);
        e->setAttribute("bassMotion", k.bassMotionIndex);
        e->setAttribute("bassType", k.bassTypeIndex);
        e->setAttribute("bassStyle", k.bassStyleIndex);
        e->setAttribute("bassGenre", k.bassGenreIndex);
        e->setAttribute("bassSpeed", k.bassSpeedIndex);
        e->setAttribute("bassDensity", k.bassDensity);
        e->setAttribute("bassLength", k.bassLengthIndex);
        e->setAttribute("bassForm", k.bassFormIndex);
        e->setAttribute("bassVar", k.bassVariation);
        e->setAttribute("bassNonce", k.bassNonce);
        e->setAttribute("drumsOn", k.drumsEnabled ? 1 : 0);
        e->setAttribute("drumStyle", k.drumStyleIndex);
        e->setAttribute("drumSpeed", k.drumSpeedIndex);
        e->setAttribute("drumDensity", k.drumDensity);
        e->setAttribute("drumFill", k.drumFill);
        e->setAttribute("drumLength", k.drumLengthIndex);
        e->setAttribute("drumForm", k.drumFormIndex);
        e->setAttribute("drumVar", k.drumVariation);
        e->setAttribute("drumNonce", k.drumNonce);
        e->setAttribute("strumDir", k.strumDirectionIndex);
        e->setAttribute("strumSpeed", k.strumSpeed);
        e->setAttribute("strumAmount", k.strumAmount);
        e->setAttribute("velRangeLo", k.velocityRangeLo);
        e->setAttribute("velRangeHi", k.velocityRangeHi);
        e->setAttribute("variation", k.variationIndex);
        e->setAttribute("revoice", k.revoice);
    }
    copyXmlToBinary(xml, dest);
}

void MidiToolkitProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    lastBrowserDir.clear();
    savedBrowserDirs.clear();
    savedLibraries.clear();
    // Favorites/searches accrue in Application Support — do not clear them here.
    // Host state is merged into the library at the end of this load.
    juce::StringArray hostStars;
    std::vector<SavedSearchEntry> hostSearches;
    trimEmptyMeasuresPreview = false;
    syncSessionBars.store(4);
    clipEdits.clear();
    clipGrooves.clear();
    browseMode = 0;
    starredFilter = false;
    includeSubdirs = false;
    browserSessionSearch = {};
    selectedClipPath.clear();
    activeSavedSearchIdx = -1;
    browserResultPaths.clear();
    if (data == nullptr || sizeInBytes <= 0)
    {
        library_.mergeStarsFromDisk();
        applyLibraryToMemory();
        applySharedUiSessionFromLibrary();
        lockMidiFxPassthrough();
        mirrorHostParamsFromClipState();
        return;
    }
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
    {
        if (xml->hasTagName("MidiToolkitState") || xml->hasTagName("MidiBrowserState") || xml->hasTagName("PatternFlowState"))
        {
            tweaks().density.store(juce::jlimit(0, 1,
                xml->getIntAttribute("tweakDensity", (int) Density::Comfortable)));
            tweaks().size.store(juce::jlimit(0, kNumContentSizes - 1,
                xml->getIntAttribute("tweakSize", (int) ContentSize::Medium)));
            {
                // v2: 100% == former 115% size. Remap legacy absolute percents once.
                const int raw = xml->getIntAttribute("tweakTextScalePct", 100);
                const int pct = xml->getIntAttribute("tweakTextScaleV2", 0) != 0
                    ? raw
                    : juce::roundToInt((double) raw * 100.0 / 115.0);
                tweaks().textScalePct.store(juce::jlimit(60, 150, pct));
            }
            {
                const int catalog = xml->getIntAttribute("themeCatalog", 0);
                if (catalog >= 2)
                {
                    tweaks().appearance.store(juce::jlimit(0, 2, xml->getIntAttribute("tweakAppearance", 0)));
                    tweaks().lightTheme.store(juce::jlimit(0, kNumThemesPerFamily - 1, xml->getIntAttribute("tweakLightTheme", kCursorTheme)));
                    tweaks().darkTheme.store(juce::jlimit(0, kNumThemesPerFamily - 1, xml->getIntAttribute("tweakDarkTheme", kCursorTheme)));
                }
                else if (catalog == 1)
                {
                    // Legacy catalog v1: absolute 0–9 light / 10–19 dark.
                    const int named = juce::jlimit(0, 19, xml->getIntAttribute("tweakAppearance", 5));
                    tweaks().appearance.store(named >= 10 ? (int) Appearance::Dark : (int) Appearance::Light);
                    tweaks().lightTheme.store(named < 10 ? named : kCursorTheme);
                    tweaks().darkTheme.store(named >= 10 ? named - 10 : kCursorTheme);
                }
                else
                {
                    tweaks().appearance.store(migrateThemeIndex(xml->getIntAttribute("tweakAppearance", 0), false));
                    tweaks().lightTheme.store(kCursorTheme);
                    tweaks().darkTheme.store(kCursorTheme);
                }
            }
            tweaks().showTooltips.store(xml->getIntAttribute("tweakShowTooltips", 1) != 0 ? 1 : 0);
            tweaks().fontFamily.store(juce::jlimit(0, (int) FontFamily::Count - 1,
                xml->getIntAttribute("tweakFontFamily", tweaks().fontFamily.load())));
            tweaks().surfaceStyle.store(juce::jlimit(0, (int) SurfaceStyle::Count - 1,
                xml->getIntAttribute("tweakSurfaceStyle", tweaks().surfaceStyle.load())));
            tweaks().alternateRows.store(xml->getIntAttribute("tweakAlternateRows", 1) != 0 ? 1 : 0);
            {
                const int contrast = xml->hasAttribute("tweakContrastPct")
                    ? xml->getIntAttribute("tweakContrastPct", 100)
                    : xml->getIntAttribute("tweakSeparationPct", 100);
                tweaks().contrastPct.store(juce::jlimit(50, 400, contrast));
            }
            tweaks().noteLabels.store(xml->getIntAttribute("tweakNoteLabels", 1) != 0 ? 1 : 0);
            tweaks().customPrimary.store((juce::uint32) xml->getStringAttribute("tweakCustomPrimary", "0").getHexValue64());
            tweaks().customSecondary.store((juce::uint32) xml->getStringAttribute("tweakCustomSecondary", "0").getHexValue64());
            syncSessionBars.store(juce::jlimit(1, 256, xml->getIntAttribute("syncSessionBars",
                xml->getIntAttribute("arrangementBars", syncSessionBars.load()))));
            lastBrowserDir = xml->getStringAttribute("lastBrowserDir");
            trimEmptyMeasuresPreview = xml->getIntAttribute("trimEmptyMeasuresPreview", 0) != 0;
            syncToHost.store(xml->getIntAttribute("syncToHost", 1) != 0);
            freeBpm.store(juce::jlimit(20.0, 300.0, xml->getDoubleAttribute("freeBpm", 124.0)));
            bpmMultiplier.store(juce::jlimit(0.25, 4.0, xml->getDoubleAttribute("bpmMultiplier", 1.0)));
            editorOpen = xml->getIntAttribute("editorOpen", 0) != 0;
            effectsOpen = xml->getIntAttribute("effectsOpen", 0) != 0;
            previewOpen = xml->getIntAttribute("previewOpen", 1) != 0;
            sidebarCollapsed = xml->getIntAttribute("sidebarCollapsed", 0) != 0;
            passthrough = xml->getIntAttribute("passthrough", 0) != 0;
            passthroughActive.store(passthrough);
            browseMode = juce::jlimit(0, 3, xml->getIntAttribute("browseMode", 0));
            starredFilter = xml->getIntAttribute("starredFilter", 0) != 0;
            includeSubdirs = xml->getIntAttribute("includeSubdirs", 0) != 0;
            selectedClipPath = xml->getStringAttribute("selectedClipPath");
            activeSavedSearchIdx = xml->getIntAttribute("activeSavedSearchIdx", -1);
            if (auto* session = xml->getChildByName("BrowserSession"))
            {
                browserSessionSearch = LibraryStore::browserSearchFromXml(*session);
                browserResultPaths.clear();
                for (auto* child : session->getChildIterator())
                {
                    if (!child->hasTagName("Result")) continue;
                    const auto path = child->getStringAttribute("path");
                    if (path.isNotEmpty())
                        browserResultPaths.add(path);
                }
            }
            columnVisibility.key = xml->getIntAttribute("colKey", 1) != 0;
            columnVisibility.tempo = xml->getIntAttribute("colTempo", 1) != 0;
            columnVisibility.bars = xml->getIntAttribute("colBars", 1) != 0;
            columnVisibility.kind = xml->getIntAttribute("colKind", 1) != 0;
            columnVisibility.complexity = xml->getIntAttribute("colComplexity", 0) != 0;
            columnVisibility.difNotes = xml->getIntAttribute("colDifNotes", 0) != 0;
            columnVisibility.timeSig = xml->getIntAttribute("colTimeSig", 0) != 0;
            columnVisibility.notes = xml->getIntAttribute("colNotes", 0) != 0;
            nameColumnWidth = juce::jlimit(120, 2400, xml->getIntAttribute("nameColumnWidth", 140));
            editLock = xml->getIntAttribute("editLock", 0) != 0;
            effectsLock = xml->getIntAttribute("effectsLock", 0) != 0;
            toolkitSectionOrder = xml->getStringAttribute("toolkitOrder", {});
            if (xml->hasAttribute("sectionLocks"))
                sectionLocks = (uint32_t) xml->getIntAttribute("sectionLocks", 0) & toolkitLock::All;
            else
            {
                // Migrate pre-sectionLocks presets.
                sectionLocks = 0;
                if (effectsLock)
                    sectionLocks |= toolkitLock::AnyGroove | toolkitLock::Playback;
                if (editLock)
                    sectionLocks |= toolkitLock::Pitch;
            }
            syncLockFlagsFromSections();
            lockAutoTrim = xml->getIntAttribute("lockAutoTrim", 0) != 0;
            lockedEdit = ClipEdit();
            if (xml->hasAttribute("lockOctaveAbs"))
                lockedEdit.octave = juce::jlimit(-1, 6, xml->getIntAttribute("lockOctave", -1));
            else
            {
                const int rel = juce::jlimit(-3, 3, xml->getIntAttribute("lockOctave", 0));
                lockedEdit.octave = rel == 0 ? -1 : juce::jlimit(0, 6, 4 + rel);
            }
            lockedEdit.pitchShift = juce::jlimit(-12, 12, xml->getIntAttribute("lockPitchShift", 0));
            lockedEdit.pitchInput = xml->getIntAttribute("lockPitchInput", 0) != 0;
            lockedEdit.octaveRange = juce::jlimit(0, 3, xml->getIntAttribute("lockOctaveRange", 0));
            lockedEdit.outsideRange = xml->getIntAttribute("lockOutsideRange", 1) == 0
                                           ? OutsideRangeMode::Clip
                                           : OutsideRangeMode::Fold;
            lockedEdit.pitchMin = juce::jlimit(0, 127, xml->getIntAttribute("lockPitchMin", 0));
            lockedEdit.pitchMax = juce::jlimit(0, 127, xml->getIntAttribute("lockPitchMax", 127));
            if (lockedEdit.pitchMax < lockedEdit.pitchMin)
                std::swap(lockedEdit.pitchMin, lockedEdit.pitchMax);
            {
                const int em = xml->getIntAttribute("lockExtendMult", 1);
                lockedEdit.extendMult = (em == 2 || em == 4 || em == 8) ? em : 1;
                lockedEdit.reverse = xml->getIntAttribute("lockReverse", 0) != 0;
                lockedEdit.invert = xml->getIntAttribute("lockInvert", 0) != 0;
                lockedEdit.selectedNotesOnly = xml->getIntAttribute("lockSelectedNotesOnly", 0) != 0;
            }
            lockedEdit.fitScale = xml->getIntAttribute("lockFitScale", 0) != 0;
            lockedEdit.mapToRoot = xml->getIntAttribute("lockMapToRoot", 0) != 0;
            lockedEdit.root = juce::jlimit(-1, 11, xml->getIntAttribute("lockRoot", -1));
            lockedEdit.mode = (Mode) juce::jlimit(0, kNumModes - 1,
                xml->getIntAttribute("lockMode", (int) Mode::Ionian));
            {
                const int mask = xml->getIntAttribute("lockNoteFilterMask", 0x0FFF);
                lockedEdit.noteFilterMask = (uint16_t) juce::jlimit(1, 0x0FFF, mask & 0x0FFF);
                if (lockedEdit.noteFilterMask == 0)
                    lockedEdit.noteFilterMask = 0x0FFF;
                {
                    const int raw = xml->getIntAttribute("lockNoteFilterType", (int) NoteFilterType::Off);
                    lockedEdit.noteFilterType = raw == (int) NoteFilterType::Mute ? NoteFilterType::Mute
                                              : raw == (int) NoteFilterType::Fold ? NoteFilterType::Fold
                                                                                 : NoteFilterType::Off;
                }
                lockedEdit.drumMap = xml->getIntAttribute("lockDrumMap", 0) != 0;
            }
            lockedGroove = GrooveParams();
            lockedGroove.set(0, xml->getIntAttribute("lockSwing", 0));
            lockedGroove.set(1, xml->getIntAttribute("lockPocket", 0));
            lockedGroove.set(2, xml->getIntAttribute("lockHumanize", 0));
            lockedGroove.set(3, xml->getIntAttribute("lockDynamics", 0));
            lockedGroove.set(4, xml->getIntAttribute("lockLength", 100));
            lockedGroove.set(5, xml->getIntAttribute("lockIntensity", 100));
            lockedGroove.swingGridIndex = juce::jlimit(0, 5,
                xml->getIntAttribute("lockSwingGrid", xml->getIntAttribute("lockSwingBase", 0) != 0 ? 0 : 1));
            lockedGroove.swingBase = lockedGroove.swingGridIndex == 0
                                          ? SwingBase::Sixteenth : SwingBase::Eighth;
            lockedGroove.quantizeGridIndex = juce::jlimit(0, (int) QuantizeGrid::Count - 1,
                xml->getIntAttribute("lockQuantizeGrid", (int) QuantizeGrid::Eighth));
            lockedGroove.quantizeStrength = juce::jlimit(0, 100,
                xml->getIntAttribute("lockQuantizeStrength", 0));
            lockedGroove.articulationIndex = juce::jlimit(0, (int) Articulation::Count - 1,
                xml->getIntAttribute("lockArticulation", 0));
            // Pre-Off enum: 0 was Legato. New saves stamp lockArticulationV=1.
            if (xml->getIntAttribute("lockArticulationV", 0) == 0)
                lockedGroove.articulationIndex = juce::jlimit(0, (int) Articulation::Count - 1,
                    lockedGroove.articulationIndex + 1);
            lockedGroove.articulationStrength = juce::jlimit(0, 100,
                xml->getIntAttribute("lockArticulationStrength", 0));
            lockedGroove.sustainPedalMode = juce::jlimit(0, (int) SustainPedalMode::Count - 1,
                xml->getIntAttribute("lockSustainPedal", 0));
            lockedGroove.complexityTarget = xml->getIntAttribute("lockComplexityTarget", -1);
            if (lockedGroove.complexityTarget >= 0)
                lockedGroove.complexityTarget = juce::jlimit(0, 100, lockedGroove.complexityTarget);
            lockedGroove.delayTimeIndex = juce::jlimit(0, (int) DelayTime::Count - 1,
                xml->getIntAttribute("lockDelayTime", (int) DelayTime::Eighth));
            lockedGroove.delayAmount = juce::jlimit(0, 100, xml->getIntAttribute("lockDelayAmount", 0));
            lockedGroove.delayFeedback = juce::jlimit(0, 100, xml->getIntAttribute("lockDelayFeedback", 40));
            lockedGroove.arpEnabled = xml->getIntAttribute("lockArpOn", 0) != 0;
            lockedGroove.arpInput = xml->getIntAttribute("lockArpInput", 0) != 0;
            lockedGroove.arpDirectionIndex = juce::jlimit(0, (int) ArpDirection::Count - 1,
                xml->getIntAttribute("lockArpDirection", xml->getIntAttribute("lockArpMode", 0)));
            lockedGroove.arpShapeIndex = juce::jlimit(0, (int) ArpShape::Count - 1,
                xml->getIntAttribute("lockArpShape", 0));
            lockedGroove.arpRateIndex = juce::jlimit(0, (int) DelayTime::Count - 1,
                xml->getIntAttribute("lockArpRate", (int) DelayTime::Sixteenth));
            lockedGroove.arpGate = juce::jlimit(10, 100, xml->getIntAttribute("lockArpGate", 70));
            lockedGroove.arpOctaves = juce::jlimit(1, 3, xml->getIntAttribute("lockArpOctaves", 2));
            lockedGroove.arpDensity = juce::jlimit(0, 100, xml->getIntAttribute("lockArpDensity", 55));
            lockedGroove.arpIntensity = juce::jlimit(0, 100, xml->getIntAttribute("lockArpIntensity", 70));
            lockedGroove.arpDynamics = juce::jlimit(0, 100, xml->getIntAttribute("lockArpDynamics", 55));
            lockedGroove.arpLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                xml->getIntAttribute("lockArpLength", (int) GeneratorLength::FourBars));
            lockedGroove.arpFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                xml->getIntAttribute("lockArpForm", (int) GeneratorForm::Auto));
            lockedGroove.arpStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                xml->getIntAttribute("lockArpStyle", 0));
            lockedGroove.arpGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                xml->getIntAttribute("lockArpGenre", 0));
            lockedGroove.arpMotionIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                xml->getIntAttribute("lockArpMotion", 0));
            lockedGroove.arpVariation = juce::jlimit(1, 16, xml->getIntAttribute("lockArpVar", 1));
            lockedGroove.arpNonce = xml->getIntAttribute("lockArpNonce", 0);
            lockedGroove.melodyEnabled = xml->getIntAttribute("lockMelodyOn", 0) != 0;
            lockedGroove.melodyInput = xml->getIntAttribute("lockMelodyInput", 0) != 0;
            lockedGroove.melodyStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                xml->getIntAttribute("lockMelodyStyle", 0));
            lockedGroove.melodyGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                xml->getIntAttribute("lockMelodyGenre", 0));
            lockedGroove.melodyTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                xml->getIntAttribute("lockMelodyType", 0));
            lockedGroove.melodyContourIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                xml->getIntAttribute("lockMelodyContour", 0));
            lockedGroove.melodyDensity = juce::jlimit(0, 100, xml->getIntAttribute("lockMelodyDensity", 100));
            lockedGroove.melodySpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                xml->getIntAttribute("lockMelodySpeed", (int) MelodySpeed::Medium));
            lockedGroove.melodyPhraseIndex = juce::jlimit(0, (int) MelodyPhrase::Count - 1,
                xml->getIntAttribute("lockMelodyPhrase", (int) MelodyPhrase::FourBars));
            lockedGroove.melodyLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                xml->getIntAttribute("lockMelodyLength", (int) GeneratorLength::FourBars));
            lockedGroove.melodyFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                xml->getIntAttribute("lockMelodyForm", (int) GeneratorForm::Auto));
            lockedGroove.melodyVariation = juce::jlimit(1, 16, xml->getIntAttribute("lockMelodyVar", 1));
            lockedGroove.melodyNonce = xml->getIntAttribute("lockMelodyNonce", 0);
            lockedGroove.chordsEnabled = xml->getIntAttribute("lockChordsOn", 0) != 0;
            lockedGroove.chordsInput = xml->getIntAttribute("lockChordsInput", 0) != 0;
            lockedGroove.chordVoicingIndex = juce::jlimit(0, (int) ChordVoicing::Count - 1,
                xml->getIntAttribute("lockChordVoicing", 0));
            lockedGroove.chordColorIndex = juce::jlimit(0, (int) ChordColor::Count - 1,
                xml->getIntAttribute("lockChordColor", 0));
            lockedGroove.chordGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                xml->getIntAttribute("lockChordGenre", 0));
            lockedGroove.chordRhythmIndex = juce::jlimit(0, (int) ChordRhythm::Count - 1,
                xml->getIntAttribute("lockChordRhythm", 0));
            lockedGroove.chordTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                xml->getIntAttribute("lockChordType", (int) PhraseType::Chord));
            lockedGroove.chordDensity = juce::jlimit(0, 100, xml->getIntAttribute("lockChordDensity", 100));
            lockedGroove.chordSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                xml->getIntAttribute("lockChordSpeed", (int) MelodySpeed::Medium));
            lockedGroove.chordMotionIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                xml->getIntAttribute("lockChordMotion", 0));
            lockedGroove.chordLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                xml->getIntAttribute("lockChordLength", (int) GeneratorLength::FourBars));
            lockedGroove.chordFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                xml->getIntAttribute("lockChordForm", (int) GeneratorForm::Auto));
            lockedGroove.chordVariation = juce::jlimit(1, 16, xml->getIntAttribute("lockChordVar", 1));
            lockedGroove.chordNonce = xml->getIntAttribute("lockChordNonce", 0);
            lockedGroove.bassEnabled = xml->getIntAttribute("lockBassOn", 0) != 0;
            lockedGroove.bassInput = xml->getIntAttribute("lockBassInput", 0) != 0;
            lockedGroove.bassMotionIndex = juce::jlimit(0, (int) BassMotion::Count - 1,
                xml->getIntAttribute("lockBassMotion", 0));
            lockedGroove.bassTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                xml->getIntAttribute("lockBassType", 0));
            lockedGroove.bassStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                xml->getIntAttribute("lockBassStyle", 0));
            lockedGroove.bassGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                xml->getIntAttribute("lockBassGenre", 0));
            lockedGroove.bassDensity = juce::jlimit(0, 100, xml->getIntAttribute("lockBassDensity", 100));
            lockedGroove.bassSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                xml->getIntAttribute("lockBassSpeed", (int) MelodySpeed::Medium));
            lockedGroove.bassLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                xml->getIntAttribute("lockBassLength", (int) GeneratorLength::FourBars));
            lockedGroove.bassFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                xml->getIntAttribute("lockBassForm", (int) GeneratorForm::Auto));
            lockedGroove.bassVariation = juce::jlimit(1, 16, xml->getIntAttribute("lockBassVar", 1));
            lockedGroove.bassNonce = xml->getIntAttribute("lockBassNonce", 0);
            lockedGroove.drumsEnabled = xml->getIntAttribute("lockDrumsOn", 0) != 0;
            lockedGroove.drumStyleIndex = juce::jlimit(0, (int) DrumStyle::Count - 1,
                xml->getIntAttribute("lockDrumStyle", 0));
            lockedGroove.drumSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                xml->getIntAttribute("lockDrumSpeed", (int) MelodySpeed::Medium));
            lockedGroove.drumDensity = juce::jlimit(0, 100, xml->getIntAttribute("lockDrumDensity", 50));
            lockedGroove.drumFill = juce::jlimit(0, 100, xml->getIntAttribute("lockDrumFill", 35));
            lockedGroove.drumLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                xml->getIntAttribute("lockDrumLength", (int) GeneratorLength::FourBars));
            lockedGroove.drumFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                xml->getIntAttribute("lockDrumForm", (int) GeneratorForm::Auto));
            lockedGroove.drumVariation = juce::jlimit(1, 16, xml->getIntAttribute("lockDrumVar", 1));
            lockedGroove.drumNonce = xml->getIntAttribute("lockDrumNonce", 0);
            lockedGroove.strumDirectionIndex = juce::jlimit(0, (int) StrumDirection::Count - 1,
                xml->getIntAttribute("lockStrumDir", 0));
            lockedGroove.strumSpeed = juce::jlimit(0, 100, xml->getIntAttribute("lockStrumSpeed", 40));
            lockedGroove.strumAmount = juce::jlimit(0, 100, xml->getIntAttribute("lockStrumAmount", 0));
            lockedGroove.velocityRangeLo = juce::jlimit(1, 127, xml->getIntAttribute("lockVelRangeLo", 1));
            lockedGroove.velocityRangeHi = juce::jlimit(1, 127, xml->getIntAttribute("lockVelRangeHi", 127));
            if (lockedGroove.velocityRangeHi < lockedGroove.velocityRangeLo)
                std::swap(lockedGroove.velocityRangeLo, lockedGroove.velocityRangeHi);
            lockedGroove.variationIndex = juce::jlimit(0, kMaxVariations, xml->getIntAttribute("lockVariation", 0));
            lockedGroove.revoice = juce::jlimit(0, kMaxRevoice, xml->getIntAttribute("lockRevoice", 0));
            for (auto* child : xml->getChildIterator())
            {
                if (child->hasTagName("SavedFolder"))
                {
                    auto folder = LibraryStore::savedLibraryFromXml(*child);
                    if (folder.path.isNotEmpty() && juce::File(folder.path).isDirectory()
                        && !savedBrowserDirs.contains(folder.path))
                    {
                        savedBrowserDirs.add(folder.path);
                        savedLibraries.push_back(std::move(folder));
                    }
                }
                else if (child->hasTagName("StarredFile"))
                {
                    const auto path = child->getStringAttribute("path");
                    if (path.isNotEmpty() && !hostStars.contains(path))
                        hostStars.add(path);
                }
                else if (child->hasTagName("SavedSearch"))
                {
                    SavedSearchEntry entry;
                    entry.name = child->getStringAttribute("name");
                    entry.rootPath = child->getStringAttribute("root");
                    entry.search = LibraryStore::browserSearchFromXml(*child);
                    for (auto* pathEl : child->getChildIterator())
                        if (pathEl->hasTagName("Path") || pathEl->hasTagName("Result"))
                        {
                            const auto p = pathEl->hasAttribute("value")
                                ? pathEl->getStringAttribute("value")
                                : pathEl->getStringAttribute("path");
                            if (p.isNotEmpty())
                                entry.resultPaths.add(p);
                        }
                    if (entry.name.isNotEmpty())
                        hostSearches.push_back(std::move(entry));
                }
                else if (child->hasTagName("ClipEdit"))
                {
                    const auto path = child->getStringAttribute("path");
                    if (path.isEmpty()) continue;
                    ClipEdit e;
                    if (child->hasAttribute("octaveAbs"))
                        e.octave = juce::jlimit(-1, 6, child->getIntAttribute("octave", -1));
                    else
                    {
                        const int rel = juce::jlimit(-3, 3, child->getIntAttribute("octave", 0));
                        e.octave = rel == 0 ? -1 : juce::jlimit(0, 6, 4 + rel);
                    }
                    e.pitchShift = juce::jlimit(-12, 12, child->getIntAttribute("pitchShift", 0));
                    e.pitchInput = child->getIntAttribute("pitchInput", 0) != 0;
                    e.octaveRange = juce::jlimit(0, 3, child->getIntAttribute("octaveRange", 0));
                    e.outsideRange = child->getIntAttribute("outsideRange", 1) == 0
                                         ? OutsideRangeMode::Clip
                                         : OutsideRangeMode::Fold;
                    e.pitchMin = juce::jlimit(0, 127, child->getIntAttribute("pitchMin", 0));
                    e.pitchMax = juce::jlimit(0, 127, child->getIntAttribute("pitchMax", 127));
                    if (e.pitchMax < e.pitchMin)
                        std::swap(e.pitchMin, e.pitchMax);
                    {
                        const int em = child->getIntAttribute("extendMult", 1);
                        e.extendMult = (em == 2 || em == 4 || em == 8) ? em : 1;
                    }
                    e.reverse = child->getIntAttribute("reverse", 0) != 0;
                    e.invert = child->getIntAttribute("invert", 0) != 0;
                    e.selectedNotesOnly = child->getIntAttribute("selectedNotesOnly", 0) != 0;
                    e.fitScale = child->getIntAttribute("fitScale", 0) != 0;
                    e.mapToRoot = child->getIntAttribute("mapToRoot", 0) != 0;
                    e.root = juce::jlimit(-1, 11, child->getIntAttribute("root", -1));
                    e.mode = (Mode) juce::jlimit(0, kNumModes - 1,
                                                 child->getIntAttribute("mode", (int) Mode::Ionian));
                    {
                        const int mask = child->getIntAttribute("noteFilterMask", 0x0FFF);
                        e.noteFilterMask = (uint16_t) juce::jlimit(1, 0x0FFF, mask & 0x0FFF);
                        if (e.noteFilterMask == 0)
                            e.noteFilterMask = 0x0FFF;
                        {
                            const int raw = child->getIntAttribute("noteFilterType", (int) NoteFilterType::Off);
                            e.noteFilterType = raw == (int) NoteFilterType::Mute ? NoteFilterType::Mute
                                             : raw == (int) NoteFilterType::Fold ? NoteFilterType::Fold
                                                                                : NoteFilterType::Off;
                        }
                        e.drumMap = child->getIntAttribute("drumMap", 0) != 0;
                    }
                    const auto removedAttr = child->getStringAttribute("removedBars");
                    if (removedAttr.isNotEmpty())
                    {
                        for (const auto& part : juce::StringArray::fromTokens(removedAttr, ",", ""))
                        {
                            const int b = part.getIntValue();
                            if (b >= 0)
                                e.removedBars.push_back(b);
                        }
                        std::sort(e.removedBars.begin(), e.removedBars.end());
                        e.removedBars.erase(std::unique(e.removedBars.begin(), e.removedBars.end()),
                                            e.removedBars.end());
                        const auto scopeAttr = child->getStringAttribute("trimScope");
                        for (const auto& part : juce::StringArray::fromTokens(scopeAttr, ",", ""))
                            if (part.isNotEmpty())
                                e.trimScope.insert(part.getIntValue());
                    }
                    else
                    {
                        e.legacyTrimLead = juce::jmax(0, child->getIntAttribute("trimLead", 0));
                        e.legacyTrimTail = juce::jmax(0, child->getIntAttribute("trimTail", 0));
                    }
                    for (auto* m : child->getChildIterator())
                    {
                        if (m->hasTagName("Move"))
                            e.moves[m->getIntAttribute("id")] = {
                                m->getIntAttribute("dPitch"), m->getIntAttribute("dStep"),
                                m->getDoubleAttribute("dLen", 0.0) };
                        else if (m->hasTagName("Vel"))
                            e.velocities[m->getIntAttribute("id")] =
                                juce::jlimit(1, 127, m->getIntAttribute("v", 100));
                        else if (m->hasTagName("Del"))
                            e.deleted.insert(m->getIntAttribute("id"));
                    }
                    clipEdits[path] = std::move(e);
                }
                else if (child->hasTagName("ClipGroove"))
                {
                    const auto path = child->getStringAttribute("path");
                    if (path.isEmpty()) continue;
                    GrooveParams k;
                    k.set(0, child->getIntAttribute("swing", 0));
                    k.set(1, child->getIntAttribute("pocket", 0));
                    k.set(2, child->getIntAttribute("humanize", 0));
                    k.set(3, child->getIntAttribute("dynamics", 0));
                    k.set(4, child->getIntAttribute("length", 100));
                    // Legacy sessions stored Intensity default as 80; treat missing as 100 (neutral).
                    k.set(5, child->getIntAttribute("intensity", 100));
                    k.swingBase = child->getIntAttribute("swingBase", 0) != 0
                                      ? SwingBase::Sixteenth : SwingBase::Eighth;
                    k.swingGridIndex = juce::jlimit(0, 5,
                        child->getIntAttribute("swingGrid", k.swingBase == SwingBase::Sixteenth ? 0 : 1));
                    k.quantizeGridIndex = juce::jlimit(0, (int) QuantizeGrid::Count - 1,
                        child->getIntAttribute("quantizeGrid", (int) QuantizeGrid::Eighth));
                    k.quantizeStrength = juce::jlimit(0, 100, child->getIntAttribute("quantizeStrength", 0));
                    k.articulationIndex = juce::jlimit(0, (int) Articulation::Count - 1,
                        child->getIntAttribute("articulation", 0));
                    // Pre-Off enum: 0 was Legato. New saves stamp articulationV=1.
                    if (child->getIntAttribute("articulationV", 0) == 0)
                        k.articulationIndex = juce::jlimit(0, (int) Articulation::Count - 1,
                            k.articulationIndex + 1);
                    k.articulationStrength = juce::jlimit(0, 100,
                        child->getIntAttribute("articulationStrength", 0));
                    k.sustainPedalMode = juce::jlimit(0, (int) SustainPedalMode::Count - 1,
                        child->getIntAttribute("sustainPedal", 0));
                    k.complexityTarget = child->getIntAttribute("complexityTarget", -1);
                    if (k.complexityTarget >= 0)
                        k.complexityTarget = juce::jlimit(0, 100, k.complexityTarget);
                    k.delayTimeIndex = juce::jlimit(0, (int) DelayTime::Count - 1,
                        child->getIntAttribute("delayTime", (int) DelayTime::Eighth));
                    k.delayAmount = juce::jlimit(0, 100, child->getIntAttribute("delayAmount", 0));
                    k.delayFeedback = juce::jlimit(0, 100, child->getIntAttribute("delayFeedback", 40));
                    k.arpEnabled = child->getIntAttribute("arpOn", 0) != 0;
                    k.arpInput = child->getIntAttribute("arpInput", 0) != 0;
                    k.arpDirectionIndex = juce::jlimit(0, (int) ArpDirection::Count - 1,
                        child->getIntAttribute("arpDirection", child->getIntAttribute("arpMode", 0)));
                    k.arpShapeIndex = juce::jlimit(0, (int) ArpShape::Count - 1,
                        child->getIntAttribute("arpShape", 0));
                    k.arpRateIndex = juce::jlimit(0, (int) DelayTime::Count - 1,
                        child->getIntAttribute("arpRate", (int) DelayTime::Sixteenth));
                    k.arpGate = juce::jlimit(10, 100, child->getIntAttribute("arpGate", 70));
                    k.arpOctaves = juce::jlimit(1, 3, child->getIntAttribute("arpOctaves", 2));
                    k.arpDensity = juce::jlimit(0, 100, child->getIntAttribute("arpDensity", 55));
                    k.arpIntensity = juce::jlimit(0, 100, child->getIntAttribute("arpIntensity", 70));
                    k.arpDynamics = juce::jlimit(0, 100, child->getIntAttribute("arpDynamics", 55));
                    k.arpLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                        child->getIntAttribute("arpLength", (int) GeneratorLength::FourBars));
                    k.arpFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                        child->getIntAttribute("arpForm", (int) GeneratorForm::Auto));
                    k.arpStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                        child->getIntAttribute("arpStyle", 0));
                    k.arpGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                        child->getIntAttribute("arpGenre", 0));
                    k.arpMotionIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                        child->getIntAttribute("arpMotion", 0));
                    k.arpVariation = juce::jlimit(1, 16, child->getIntAttribute("arpVar", 1));
                    k.arpNonce = child->getIntAttribute("arpNonce", 0);
                    k.melodyEnabled = child->getIntAttribute("melodyOn", 0) != 0;
                    k.melodyInput = child->getIntAttribute("melodyInput", 0) != 0;
                    k.melodyStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                        child->getIntAttribute("melodyStyle", 0));
                    k.melodyGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                        child->getIntAttribute("melodyGenre", 0));
                    k.melodyTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                        child->getIntAttribute("melodyType", 0));
                    k.melodyContourIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                        child->getIntAttribute("melodyContour", 0));
                    k.melodySpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                        child->getIntAttribute("melodySpeed", (int) MelodySpeed::Medium));
                    k.melodyDensity = juce::jlimit(0, 100, child->getIntAttribute("melodyDensity", 100));
                    k.melodyPhraseIndex = juce::jlimit(0, (int) MelodyPhrase::Count - 1,
                        child->getIntAttribute("melodyPhrase", (int) MelodyPhrase::FourBars));
                    k.melodyLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                        child->getIntAttribute("melodyLength", (int) GeneratorLength::FourBars));
                    k.melodyFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                        child->getIntAttribute("melodyForm", (int) GeneratorForm::Auto));
                    k.melodyVariation = juce::jlimit(1, 16, child->getIntAttribute("melodyVar", 1));
                    k.melodyNonce = child->getIntAttribute("melodyNonce", 0);
                    k.chordsEnabled = child->getIntAttribute("chordsOn", 0) != 0;
                    k.chordsInput = child->getIntAttribute("chordsInput", 0) != 0;
                    k.chordVoicingIndex = juce::jlimit(0, (int) ChordVoicing::Count - 1,
                        child->getIntAttribute("chordVoicing", 0));
                    k.chordColorIndex = juce::jlimit(0, (int) ChordColor::Count - 1,
                        child->getIntAttribute("chordColor", 0));
                    k.chordGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                        child->getIntAttribute("chordGenre", 0));
                    k.chordRhythmIndex = juce::jlimit(0, (int) ChordRhythm::Count - 1,
                        child->getIntAttribute("chordRhythm", 0));
                    k.chordTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                        child->getIntAttribute("chordType", (int) PhraseType::Chord));
                    k.chordSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                        child->getIntAttribute("chordSpeed", (int) MelodySpeed::Medium));
                    k.chordDensity = juce::jlimit(0, 100, child->getIntAttribute("chordDensity", 100));
                    k.chordMotionIndex = juce::jlimit(0, (int) MelodyContour::Count - 1,
                        child->getIntAttribute("chordMotion", 0));
                    k.chordLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                        child->getIntAttribute("chordLength", (int) GeneratorLength::FourBars));
                    k.chordFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                        child->getIntAttribute("chordForm", (int) GeneratorForm::Auto));
                    k.chordVariation = juce::jlimit(1, 16, child->getIntAttribute("chordVar", 1));
                    k.chordNonce = child->getIntAttribute("chordNonce", 0);
                    k.bassEnabled = child->getIntAttribute("bassOn", 0) != 0;
                    k.bassInput = child->getIntAttribute("bassInput", 0) != 0;
                    k.bassMotionIndex = juce::jlimit(0, (int) BassMotion::Count - 1,
                        child->getIntAttribute("bassMotion", 0));
                    k.bassTypeIndex = juce::jlimit(0, (int) PhraseType::Count - 1,
                        child->getIntAttribute("bassType", 0));
                    k.bassStyleIndex = juce::jlimit(0, (int) MelodyStyle::Count - 1,
                        child->getIntAttribute("bassStyle", 0));
                    k.bassGenreIndex = juce::jlimit(0, (int) GeneratorGenre::Count - 1,
                        child->getIntAttribute("bassGenre", 0));
                    k.bassSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                        child->getIntAttribute("bassSpeed", (int) MelodySpeed::Medium));
                    k.bassDensity = juce::jlimit(0, 100, child->getIntAttribute("bassDensity", 100));
                    k.bassLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                        child->getIntAttribute("bassLength", (int) GeneratorLength::FourBars));
                    k.bassFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                        child->getIntAttribute("bassForm", (int) GeneratorForm::Auto));
                    k.bassVariation = juce::jlimit(1, 16, child->getIntAttribute("bassVar", 1));
                    k.bassNonce = child->getIntAttribute("bassNonce", 0);
                    k.drumsEnabled = child->getIntAttribute("drumsOn", 0) != 0;
                    k.drumStyleIndex = juce::jlimit(0, (int) DrumStyle::Count - 1,
                        child->getIntAttribute("drumStyle", 0));
                    k.drumSpeedIndex = juce::jlimit(0, (int) MelodySpeed::Count - 1,
                        child->getIntAttribute("drumSpeed", (int) MelodySpeed::Medium));
                    k.drumDensity = juce::jlimit(0, 100, child->getIntAttribute("drumDensity", 50));
                    k.drumFill = juce::jlimit(0, 100, child->getIntAttribute("drumFill", 35));
                    k.drumLengthIndex = juce::jlimit(0, (int) GeneratorLength::Count - 1,
                        child->getIntAttribute("drumLength", (int) GeneratorLength::FourBars));
                    k.drumFormIndex = juce::jlimit(0, (int) GeneratorForm::Count - 1,
                        child->getIntAttribute("drumForm", (int) GeneratorForm::Auto));
                    k.drumVariation = juce::jlimit(1, 16, child->getIntAttribute("drumVar", 1));
                    k.drumNonce = child->getIntAttribute("drumNonce", 0);
                    k.strumDirectionIndex = juce::jlimit(0, (int) StrumDirection::Count - 1,
                        child->getIntAttribute("strumDir", 0));
                    k.strumSpeed = juce::jlimit(0, 100, child->getIntAttribute("strumSpeed", 40));
                    k.strumAmount = juce::jlimit(0, 100, child->getIntAttribute("strumAmount", 0));
                    k.velocityRangeLo = juce::jlimit(1, 127, child->getIntAttribute("velRangeLo", 1));
                    k.velocityRangeHi = juce::jlimit(1, 127, child->getIntAttribute("velRangeHi", 127));
                    if (k.velocityRangeHi < k.velocityRangeLo)
                        std::swap(k.velocityRangeLo, k.velocityRangeHi);
                    k.variationIndex = juce::jlimit(0, kMaxVariations, child->getIntAttribute("variation", 0));
                    k.revoice = juce::jlimit(0, kMaxRevoice, child->getIntAttribute("revoice", 0));
                    clipGrooves[path] = k;
                }
            }
        }
    }

    // App library (Application Support) is the accruing source of truth.
    // Pull disk + host/project stars together so favorites keep growing.
    library_.mergeStarsFromDisk();
    library_.mergeFromPluginState(hostStars, hostSearches);
    applyLibraryToMemory();

    // Folder / search / layout / tweaks are shared across every instance and
    // project — always prefer the last-used workspace from the app library.
    // (Host XML still carries them for older builds / portability.)
    if (library_.hasUiSession)
        applySharedUiSessionFromLibrary();
    else
    {
        // First run after upgrade: seed the library from whatever host state
        // (or defaults) we just loaded so the next instance inherits it.
        persistSharedUiSession();
    }
    lockMidiFxPassthrough();
    // Clip XML stays the source; parameters mirror the active clip's Toolkit state.
    mirrorHostParamsFromClipState();
}

juce::AudioProcessorEditor* MidiToolkitProcessor::createEditor()
{
    return new MidiToolkitEditor(*this);
}

} // namespace pflow

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new pflow::MidiToolkitProcessor();
}
