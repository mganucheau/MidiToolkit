#include "PianoRollEditor.h"
#include "BrowserPanels.h"
#include <algorithm>

namespace pflow {

namespace {
// -1 = Clip (fit width + note range); else N bars across view.
constexpr int kBarsZoomChoices[] = { -1, 2, 4, 8, 16 };
constexpr int kDivisionChoices[] = { 16, 8, 4, 2, 1 };  // steps per grid unit
} // namespace

void PitchRowMap::fit(const std::vector<RollNote>& notes, float height, int rootPc, int minRange)
{
    rootPc = juce::jlimit(0, 11, rootPc);
    int loN = 127, hiN = 0;
    for (const auto& n : notes)
    {
        loN = juce::jmin(loN, n.pitch);
        hiN = juce::jmax(hiN, n.pitch);
    }
    if (notes.empty()) { loN = 60 + rootPc; hiN = loN; }

    // One note lane above the highest note and one below the lowest.
    int lo = juce::jlimit(0, 126, loN - 1);
    int hi = juce::jlimit(lo + 1, 127, hiN + 1);
    while (hi - lo + 1 < minRange)
    {
        if (lo > 0) --lo;
        if (hi - lo + 1 >= minRange) break;
        if (hi < 127) ++hi;
        else if (lo > 0) --lo;
        else break;
    }
    minPitch = lo;
    maxPitch = hi;
    rowH = height / (float) juce::jmax(1, numRows());
}

double effectiveVelocity(const RollNote& n, const GrooveParams& k)
{
    return noteVelocityWithBase(juce::jlimit(0.04, 1.0, n.fileVelocity / 127.0), n, k);
}

void PianoRollMini::setNotes(std::vector<RollNote> resolvedGrooved, int numBars,
                             const GrooveParams& groove, int root,
                             std::vector<RollNote> frame, Mode m, int div,
                             uint16_t filterMask)
{
    notes = std::move(resolvedGrooved);
    frameNotes = frame.empty() ? notes : std::move(frame);
    bars = juce::jmax(1, numBars);
    knobs = groove;
    rootPc = juce::jlimit(0, 11, root);
    mode = m;
    divisionSteps = juce::jmax(1, div);
    noteFilterMask = (uint16_t) (filterMask == 0 ? 0x0FFF : (filterMask & 0x0FFF));
    repaint();
}

void PianoRollMini::setPlayheadStep(double step, bool isPlaying)
{
    playheadStep = step;
    playing = isPlaying;
    repaint();
}

void PianoRollMini::setTimeStretch(double stretch)
{
    timeStretch = juce::jmax(0.25, stretch);
    repaint();
}

double PianoRollMini::playheadFraction() const
{
    const double total = (double) bars * kStepsPerBar * timeStretch;
    return total > 0.0 ? juce::jlimit(0.0, 1.0, playheadStep * timeStretch / total) : 0.0;
}

void PianoRollMini::paint(juce::Graphics& g)
{
    // Labelled preview roll (direction 3): ruler with bar numbers, key gutter,
    // distinct black-key lanes, a C line per octave, bar > beat grid, notes in the
    // clip colour with a dark edge, and the play-colour playhead with a ruler marker. No velocity lane in the preview.
    auto b = getLocalBounds().toFloat();
    g.setColour(ds::surface200());
    g.fillRect(b);

    auto ruler = b.removeFromTop((float) kRulerH);
    auto gutter = b.removeFromLeft(kGutterW);
    ruler.removeFromLeft(kGutterW);

    // Ruler band and gutter corner.
    g.setColour(ds::surface100());
    g.fillRect(getLocalBounds().toFloat().withHeight((float) kRulerH));
    g.setColour(ds::line());
    g.fillRect(0.0f, (float) kRulerH - 1.0f, (float) getWidth(), 1.0f);
    g.fillRect(gutter.getRight() - 1.0f, 0.0f, 1.0f, (float) getHeight());

    PitchRowMap map;
    // At least one octave. A short or empty clip must not stretch two keys
    // across the whole preview.
    map.fit(frameNotes.empty() ? notes : frameNotes, b.getHeight(), rootPc, 12);
    const double totalSteps = (double) bars * kStepsPerBar * timeStretch;
    const float pps = b.getWidth() / (float) juce::jmax(1.0, totalSteps);

    for (int p = map.minPitch; p <= map.maxPitch; ++p)
    {
        const float y = b.getY() + map.yForPitchTop(p, b.getHeight());
        const float h = map.rowH;
        if (y + h < b.getY() || y > b.getBottom()) continue;
        const bool black = isBlackKeyPitch(p);
        g.setColour(black ? colours::rollShade() : colours::rollBg());
        g.fillRect(b.getX(), y, b.getWidth(), h);
        if (!black)
        {
            auto key = juce::Rectangle<float>(gutter.getX(), y, gutter.getWidth() - 1.0f, h);
            g.setColour(colours::kbWhite());
            g.fillRect(key);
            if ((noteFilterMask & (uint16_t) (1u << (p % 12))) == 0)
            {
                g.setColour(ds::trk().withAlpha(0.55f));
                g.fillRect(key);
            }
            g.setColour(contrastLineOn(colours::kbWhite()));
            g.fillRect(key.getX(), y + h - 0.5f, key.getWidth(), 0.5f);
        }
        if ((noteFilterMask & (uint16_t) (1u << (p % 12))) == 0)
        {
            g.setColour(ds::surface000().withAlpha(0.55f));
            g.fillRect(b.getX(), y, b.getWidth(), h);
        }
        // Octave line under every C (the B|C boundary). Stays in the roll, not on the keys.
        if (p % 12 == 0)
        {
            g.setColour(ds::line());
            g.fillRect(b.getX(), y + h - 1.0f, b.getWidth(), 1.0f);
        }
    }

    // Black keys sit on top of the white keys, shorter, like the piano roll gutter.
    for (int p = map.minPitch; p <= map.maxPitch; ++p)
    {
        if (!isBlackKeyPitch(p))
            continue;
        const float y = b.getY() + map.yForPitchTop(p, b.getHeight());
        const float h = map.rowH;
        if (y + h < b.getY() || y > b.getBottom())
            continue;
        const float keyW = (gutter.getWidth() - 1.0f) * 0.62f;
        auto key = juce::Rectangle<float>(gutter.getX(), y + 0.5f, keyW, juce::jmax(1.0f, h - 1.0f));
        const float rad = juce::jmin(2.0f, h * 0.25f);
        g.setColour(colours::kbBlack());
        g.fillRoundedRectangle(key, rad);
        if ((noteFilterMask & (uint16_t) (1u << (p % 12))) == 0)
        {
            g.setColour(ds::tx3());
            g.fillRoundedRectangle(key, rad);
        }
    }

    // Grid hierarchy: bar lines strong, beat lines lighter. Bar numbers in the ruler.
    const int displayBars = juce::jmax(1, (int) std::lround((double) bars * timeStretch));
    const int every = displayBars > 16 ? 4 : (displayBars > 8 ? 2 : 1);
    g.setFont(monoFontFixed(11.0f));
    for (int bar = 0; bar < displayBars; ++bar)
    {
        const float x = b.getX() + (float) (bar * kStepsPerBar) * pps;
        const auto gridInk = contrastLineOn(colours::rollBg());
        if (displayBars <= 8)
        {
            g.setColour(gridInk.withAlpha(0.55f));
            for (int q = 1; q < 4; ++q)
            {
                const float qx = std::round(x + (float) (q * kStepsPerBar / 4) * pps);
                g.fillRect(qx, b.getY(), 1.0f, b.getHeight());
            }
        }
        if (bar > 0)
        {
            g.setColour(gridInk.withAlpha(0.95f));
            g.fillRect(std::round(x), b.getY(), 2.0f, b.getHeight());
        }
        g.setColour(ds::inkMuted());
        g.fillRect(std::round(x), 0.0f, 1.0f, (float) kRulerH);
        if (bar % every == 0)
        {
            g.setColour(ds::ink());
            g.drawText(juce::String(bar + 1), juce::Rectangle<float>(x + 3.0f, 0.0f, 40.0f, (float) kRulerH - 1.0f),
                       juce::Justification::centredLeft, false);
        }
    }

    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(b.toNearestInt());
        for (const auto& n : notes)
        {
            const double v = effectiveVelocity(n, knobs);
            auto r = juce::Rectangle<float>(
                b.getX() + (float) (n.start * timeStretch) * pps + 0.5f,
                b.getY() + map.yForPitchTop(n.pitch, b.getHeight()) + 0.5f,
                juce::jmax(2.0f, (float) (n.len * timeStretch) * pps - 1.0f),
                juce::jmax(2.0f, map.rowH - 1.0f));
            const float rad = juce::jmin(2.5f, r.getHeight() * 0.3f);
            auto fillCol = noteColour.interpolatedWith(ds::surface000(), (float) (1.0 - v) * 0.72f);
            const auto fill = fillCol.withAlpha((float) (0.78 + 0.22 * v));
            {
                juce::Path path;
                path.addRoundedRectangle(r, rad);
                juce::Graphics::ScopedSaveState ss(g);
                g.reduceClipRegion(path);
                g.setColour(fill);
                g.fillRect(r);
                g.setColour(fill.brighter(0.22f).withAlpha(0.35f));
                g.fillRect(r.withTrimmedBottom(r.getHeight() * 0.45f));
            }
            g.setColour(fillCol.darker(0.45f).withAlpha(0.85f));
            g.drawRoundedRectangle(r.reduced(0.5f), rad, 1.0f);
        }
    }

    if (playing)
    {
        const float x = b.getX() + (float) (playheadStep * timeStretch) * pps;
        g.setColour(ds::play());
        g.fillRect(x - 0.5f, 0.0f, 1.5f, (float) getHeight());
        juce::Path tri;
        tri.addTriangle(x - 4.5f, 0.0f, x + 5.0f, 0.0f, x + 0.25f, 7.0f);
        g.fillPath(tri);
    }
}

// ── PianoRollEditor ──────────────────────────────────────────────────────────

PianoRollEditor::PianoRollEditor()
{
    setWantsKeyboardFocus(true);
    // Capture clicks on nested roll/toolbar controls for sticky key-nav.
    addMouseListener(this, true);

    // Instrument strip
    octaveStepper.minValue = -3;
    octaveStepper.maxValue = 3;
    octaveStepper.onChange = [this](int v) { applyEdit([v](ClipEdit& e) { e.octave = v; }); };
    addAndMakeVisible(octaveStepper);

    for (int i = 0; i < 12; ++i)
        rootPicker.addItem(kNoteNames[(size_t) i], i + 1);
    rootPicker.setTextWhenNothingSelected("-");
    rootPicker.setWantsKeyboardFocus(false);
    rootPicker.onChange = [this]
    {
        const int id = rootPicker.getSelectedId();
        if (id > 0)
            applyEdit([id](ClipEdit& e) { e.root = id - 1; });
    };
    addAndMakeVisible(rootPicker);

    // Major / Minor first for discoverability; IDs still map to Mode enum values.
    static constexpr Mode kModeOrder[] = {
        Mode::Ionian, Mode::Aeolian, Mode::Dorian, Mode::Phrygian,
        Mode::Lydian, Mode::Mixolydian, Mode::Locrian
    };
    for (auto m : kModeOrder)
        modePicker.addItem(modeName(m), (int) m + 1);
    modePicker.setWantsKeyboardFocus(false);
    modePicker.onChange = [this]
    {
        const int id = modePicker.getSelectedId();
        if (id > 0)
            applyEdit([id](ClipEdit& e) { e.mode = (Mode) (id - 1); });
    };
    addAndMakeVisible(modePicker);

    fitSwitch.onText = "snapping";
    fitSwitch.onClick = [this]
    {
        const bool on = fitSwitch.getToggleState();
        applyEdit([on](ClipEdit& e)
        {
            e.fitScale = on;
            if (on && e.root < 0) e.root = 0;   // default to C
        });
    };
    addAndMakeVisible(fitSwitch);

    mapSwitch.onClick = [this]
    {
        const bool on = mapSwitch.getToggleState();
        applyEdit([on](ClipEdit& e)
        {
            e.mapToRoot = on;
            if (on && e.root < 0) e.root = 0;   // default to C
        });
    };
    addAndMakeVisible(mapSwitch);

    // Pitch lock lives in EffectsInspector; keep member for ABI but hide it.
    btnLock.setComponentID({});
    btnLock.setVisible(false);
    btnLock.onClick = nullptr;
    addChildComponent(btnLock);

    // Toolbar
    btnRevert.setVisible(false);

    btnRevertNotes.setComponentID("btnRevertNotes");
    btnRevertNotes.setTooltip("Discard note edits (moves, velocities, deletions)");
    btnRevertNotes.onClick = [this] { revertNoteEdits(); };
    addAndMakeVisible(btnRevertNotes);

    btnFold.setComponentID("btnFold");
    btnFold.accentText = true;
    btnFold.setTooltip("Show only notes that appear in the clip (fold empty pitches)");
    btnFold.onClick = [this]
    {
        folded = !folded;
        btnFold.active = folded;
        btnFold.repaint();
        rebuildResolved();
        updateRollSize();
        scrollToContent();
        rollContent.repaint();
        gutter.repaint();
    };
    addAndMakeVisible(btnFold);

    btnScale.setComponentID("btnScale");
    btnScale.accentText = true;
    btnScale.setTooltip("Hide pitches outside the selected scale");
    btnScale.onClick = [this]
    {
        scaleFiltered = !scaleFiltered;
        btnScale.active = scaleFiltered;
        btnScale.repaint();
        rebuildResolved();
        updateRollSize();
        scrollToContent();
        rollContent.repaint();
        gutter.repaint();
    };
    addAndMakeVisible(btnScale);

    btnFit.setComponentID("btnFit");
    btnFit.setTooltip("Fit all notes in view, with one empty row above and below");
    btnFit.onClick = [this]
    {
        // Collapsed rows were trimmed by the last fit; rebuild the full list first.
        if (rowsCollapsed())
            rebuildResolved();
        zoomToClip();
    };
    addAndMakeVisible(btnFit);

    barsZoomPopup.setItems({ "Clip", "2 bars", "4 bars", "8 bars", "16 bars" }, 0);
    barsZoomPopup.setWantsKeyboardFocus(false);
    barsZoomPopup.onChange = [this](int) { applyBarsZoomFromPopup(); };
    addAndMakeVisible(barsZoomPopup);

    divisionPopup.setItems({ "1 bar", "1/2", "1/4", "1/8", "1/16" }, divisionPopupIndex());
    divisionPopup.setWantsKeyboardFocus(false);
    divisionPopup.onChange = [this](int) { applyDivisionFromPopup(); };
    addAndMakeVisible(divisionPopup);

    btnZoomOut.setVisible(false);
    btnZoomIn.setVisible(false);
    selBadge.setVisible(false);

    // Roll
    addAndMakeVisible(gutter);
    addAndMakeVisible(timeRuler);
    rollViewport.setViewedComponent(&rollContent, false);
    rollViewport.setScrollBarsShown(false, true, false, true);
    rollViewport.setScrollBarThickness(10);
    rollViewport.onScrolled = [this]
    {
        gutter.repaint();
        velocityLane.repaint();
        timeRuler.repaint();
    };
    addAndMakeVisible(rollViewport);

    addAndMakeVisible(velocityLane);

    addAndMakeVisible(scalePanel);
    scalePanel.setVisible(false);

    // Empty directory / no selection: show piano roll + grid with no notes.
    resolved.bars = 4;
}

PianoRollEditor::~PianoRollEditor() = default;

void PianoRollEditor::lookAndFeelChanged()
{
    if (hasClip)
        noteColour = kindClipColour(clip.kind);
    repaint();
}

// ── model → view ─────────────────────────────────────────────────────────────

void PianoRollEditor::setClip(const StepClip& c, const ClipEdit& e, const GrooveParams& k)
{
    const bool sameClip = hasClip && clip.filePath == c.filePath && clip.name == c.name;
    const int prevBars = hasClip ? resolved.bars : -1;
    hasClip = true;
    clip = c;
    noteColour = kindClipColour(c.kind);
    edit = e;
    groove = k;
    rebuildResolved();
    refreshControls();
    // New clip, length change, or clip-fit mode → refit to note range (±1).
    // Invert / octave / delete keep the same path but move the pitch window.
    if (!sameClip || resolved.bars != prevBars || visibleBarsZoom < 0)
    {
        if (!sameClip)
            selection.clear();
        if (!sameClip || resolved.bars != prevBars)
            resetLoopToClip();
        else
            setLoopSteps(loopStartStep, loopEndStep, false);
        visibleBarsZoom = -1; // Clip — fit width + note range
        zoomX = 1.0f;
        barsZoomPopup.setIndex(barsZoomPopupIndex(), juce::dontSendNotification);
        pendingScrollToContent = true;
        zoomToClip();
    }
    else
    {
        // Keep loop inside the (possibly trimmed) clip length.
        setLoopSteps(loopStartStep, loopEndStep, false);
        updateRollSize();
    }
    repaint();
}

void PianoRollEditor::beginRecording(const StepClip& c)
{
    recordingVisual = true;
    setClip(c, {}, {});
    setPlayheadStep(0.0, true);
}

void PianoRollEditor::setRecordingNotes(const StepClip& c, double playhead)
{
    recordingVisual = true;
    hasClip = true;
    clip = c;
    edit = {};
    groove = {};
    rebuildResolved();
    playheadStep = playhead;
    playing = true;
    updateRollSize();

    const int x = (int) contentXFromStep(playheadStep);
    const auto view = rollViewport.getViewArea();
    const int margin = juce::jmax(24, view.getWidth() / 5);
    if (view.getWidth() > 0 && (x > view.getRight() - margin || x < view.getX() + 8))
        rollViewport.setViewPosition(juce::jmax(0, x - view.getWidth() / 2), view.getY());

    rollContent.repaint();
    timeRuler.repaint();
    velocityLane.repaint();
    gutter.repaint();
    if (inputMode)
        repaint(0, 0, getWidth(), toolbarHeight()); // "Recording · bar N"
}

void PianoRollEditor::endRecording(const StepClip& c, const ClipEdit& e, const GrooveParams& g,
                                   double loopEnd)
{
    recordingVisual = false;
    setClip(c, e, g);
    repaint(0, 0, getWidth(), toolbarHeight());
    setLoopSteps(0.0, loopEnd, true);
    setPlayheadStep(0.0, false);
}

void PianoRollEditor::clearClip()
{
    hasClip = false;
    selection.clear();
    resolved = {};
    resolved.bars = 4; // empty grid placeholder
    grooved.clear();
    foldPitches.clear();
    pitchWindowActive = false;
    pitchWindowLo = 0;
    pitchWindowHi = 127;
    refreshControls();
    updateRollSize();
    repaint();
}

void PianoRollEditor::setPlayheadStep(double step, bool isPlaying)
{
    playheadStep = step;
    playing = isPlaying;
    rollContent.repaint();
    timeRuler.repaint();
    velocityLane.repaint();
}

void PianoRollEditor::setLockActive(bool locked)
{
    lockActive = locked;
    btnLock.icon = locked ? icons::lockClosed : icons::lockOpen;
    btnLock.active = locked;
    btnLock.setTooltip(locked ? "Pitch edits + trim locked while browsing"
                              : "Lock pitch edits (and trim, if active) while browsing");
    btnLock.repaint();
}

void PianoRollEditor::setTimeStretch(double stretch)
{
    const double s = juce::jmax(0.25, stretch);
    if (std::abs(s - timeStretch) < 1.0e-6) return;
    timeStretch = s;
    computePxPerStepBase();
    updateRollSize();
    rollContent.repaint();
    timeRuler.repaint();
    velocityLane.repaint();
    notifyLoopChanged();
}

void PianoRollEditor::setScalePlacement(ScalePlacement)
{
    // Pitch & Scale lives in the Effects inspector (Cupertino).
}

NoteProcessScope PianoRollEditor::processScope() const
{
    // Toolkit scope is selection-only (or whole clip). The loop region is for
    // playback / chrome — it no longer gates groove processing.
    NoteProcessScope scope;
    if (!selection.empty())
        scope.selectedIds = &selection;
    return scope;
}

std::vector<int> PianoRollEditor::noteIdsInScope() const
{
    std::vector<int> ids;
    if (!hasClip)
        return ids;
    if (!selection.empty())
    {
        ids.assign(selection.begin(), selection.end());
        return ids;
    }
    for (const auto& n : resolved.notes)
        ids.push_back(n.id);
    return ids;
}

void PianoRollEditor::setSelectedNoteIds(std::set<int> ids)
{
    selection = std::move(ids);
    rollContent.repaint();
    velocityLane.repaint();
    gutter.repaint();
}

void PianoRollEditor::selectNotesInLoop()
{
    if (!hasClip)
        return;
    selection.clear();
    for (const auto& n : grooved)
        if (n.start >= loopStartStep - 1.0e-4 && n.start < loopEndStep - 1.0e-4)
            selection.insert(n.id);
    notifySelectionChanged();
}

void PianoRollEditor::notifySelectionChanged()
{
    rebuildResolved();
    refreshControls();
    gutter.repaint();
    velocityLane.repaint();
    repaint();
    if (onSelectionChanged)
        onSelectionChanged();
}

void PianoRollEditor::rebuildResolved()
{
    if (!hasClip) return;
    const auto scope = processScope();
    resolved = resolveClip(clip, edit, nullptr, scope);
    grooved = applyClipGroove(resolved.notes, edit, groove, clip.complexity,
                              clip.kind, clip.root, edit.mode, scope);
    if (!edit.noteTimeScale.empty())
    {
        for (auto& n : grooved)
        {
            const auto it = edit.noteTimeScale.find(n.id);
            if (it == edit.noteTimeScale.end() || it->second <= 0.0)
                continue;
            n.start *= it->second;
            n.len = std::max(0.05, n.len * it->second);
        }
        double maxEnd = 0.0;
        for (const auto& n : grooved)
            maxEnd = std::max(maxEnd, n.start + n.len);
        const int needBars = (int) std::ceil(maxEnd / (double) kStepsPerBar);
        resolved.bars = std::max(resolved.bars, std::max(1, needBars));
    }
    refitClipGroove(grooved, edit, scope);

    ClipEdit noTrim = edit;
    noTrim.clearTrim();
    const auto preTrim = resolveClip(clip, noTrim);
    emptyBarIndices = emptyBars(preTrim.notes, clip.bars);

    // Fold / scale-filter rows from the notes we actually paint/hear.
    const int scaleRoot = edit.root >= 0 ? edit.root : clip.root;
    const bool filterScale = scaleFiltered && scaleRoot >= 0;
    std::set<int> pitches;
    for (const auto& n : grooved)
    {
        const int p = juce::jlimit(0, 127, n.pitch);
        if (filterScale && !pitchInScale(p, scaleRoot, edit.mode))
            continue;
        pitches.insert(p);
    }
    if (filterScale && !folded)
    {
        // Show every scale degree spanning the note range (not only note-bearing).
        int lo = 0, hi = 127;
        if (!pitches.empty())
        {
            lo = *pitches.begin();
            hi = *pitches.rbegin();
        }
        else if (!grooved.empty())
        {
            lo = hi = juce::jlimit(0, 127, grooved.front().pitch);
            for (const auto& n : grooved)
            {
                lo = std::min(lo, n.pitch);
                hi = std::max(hi, n.pitch);
            }
        }
        lo = juce::jmax(0, lo - 12);
        hi = juce::jmin(127, hi + 12);
        pitches.clear();
        for (int p = lo; p <= hi; ++p)
            if (pitchInScale(p, scaleRoot, edit.mode))
                pitches.insert(p);
    }
    foldPitches.assign(pitches.begin(), pitches.end());
}

void PianoRollEditor::applyEdit(std::function<void(ClipEdit&)> mutate)
{
    if (!hasClip) return;
    mutate(edit);
    rebuildResolved();
    setLoopSteps(loopStartStep, loopEndStep, true);
    refreshControls();
    // Refit vertical zoom whenever notes move (octave / delete / nudge).
    if (visibleBarsZoom < 0)
        zoomToClip();
    else
        updateRollSize();
    repaint();
    if (onEditChanged)
        onEditChanged(edit);
}

void PianoRollEditor::refreshTrimButtonState()
{
    const bool isTrimmed = edit.hasTrim();
    const bool hasNewEmpties = !emptyBarIndices.empty()
                               && emptyBarIndices != edit.removedBars;
    const bool showRestore = isTrimmed && !hasNewEmpties;
    const bool enabled = hasNewEmpties || isTrimmed;
    const juce::String label = showRestore ? "Restore" : "Trim empty measures";
    if (onTrimStateChanged)
        onTrimStateChanged(isTrimmed, enabled, label);
}

void PianoRollEditor::refreshControls()
{
    octaveStepper.setValue(edit.octave, juce::dontSendNotification);
    rootPicker.setSelectedId(edit.root >= 0 ? edit.root + 1 : 0, juce::dontSendNotification);
    modePicker.setSelectedId((int) edit.mode + 1, juce::dontSendNotification);
    fitSwitch.setToggleState(edit.fitScale, juce::dontSendNotification);
    mapSwitch.setToggleState(edit.mapToRoot, juce::dontSendNotification);
    mapSwitch.onText = (edit.mapToRoot && edit.root >= 0 && clip.root >= 0)
        ? juce::String(kNoteNames[(size_t) clip.root]) + juce::String(" -> ")
              + kNoteNames[(size_t) edit.root]
        : juce::String("on");
    mapSwitch.repaint();
    fitSwitch.repaint();

    refreshTrimButtonState();

    btnFold.setEnabled(hasClip && !foldPitches.empty());
    btnFold.active = folded;
    btnFold.repaint();
    const int scaleRoot = edit.root >= 0 ? edit.root : (hasClip ? clip.root : -1);
    btnScale.setEnabled(hasClip && scaleRoot >= 0);
    btnScale.active = scaleFiltered;
    btnScale.repaint();
    btnFit.setEnabled(hasClip);
    btnRevertNotes.setEnabled(hasClip && hasNoteEdits());

    // Edit badges / selection chip removed from the toolbar chrome.
    selBadge.setVisible(false);
    for (auto& chip : badgeChips)
        chip->setVisible(false);
    badgeChips.clear();
    resized();
}

void PianoRollEditor::removeBadge(const juce::String& key)
{
    applyEdit([&key](ClipEdit& e)
    {
        if (key == "oct")        e.octave = -1;
        else if (key == "scale") e.fitScale = false;
        else if (key == "map")   e.mapToRoot = false;
        else if (key == "moves") e.moves.clear();
        else if (key == "trim")  e.clearTrim();
        else if (key == "vel")   e.velocities.clear();
        else if (key == "del")   e.deleted.clear();
    });
}

void PianoRollEditor::deleteSelectedNotes()
{
    if (!hasClip || selection.empty())
        return;
    const auto ids = selection;

    // When deleting in-loop notes (e.g. after double-clicking the loop bar),
    // also trim notes that start before the loop but hang into it.
    bool anyInLoop = false;
    for (const auto& n : grooved)
        if (ids.count(n.id) > 0
            && n.start >= loopStartStep - 1.0e-4
            && n.start < loopEndStep - 1.0e-4)
        {
            anyInLoop = true;
            break;
        }

    const double loopStart = loopStartStep;
    const auto clipNotes = clip.notes;
    selection.clear();
    applyEdit([ids, anyInLoop, loopStart, clipNotes](ClipEdit& e)
    {
        for (int id : ids)
            e.deleted.insert(id);

        if (!anyInLoop)
            return;

        for (const auto& n : clipNotes)
        {
            if (ids.count(n.id) > 0 || e.deleted.count(n.id) > 0)
                continue;
            double start = n.start;
            double len = n.len;
            if (const auto it = e.moves.find(n.id); it != e.moves.end())
            {
                start += (double) it->second.dStep;
                len = std::max(0.25, n.len + it->second.dLen);
            }
            if (start >= loopStart - 1.0e-4)
                continue;
            if (start + len <= loopStart + 1.0e-4)
                continue;
            const double desiredLen = std::max(0.25, loopStart - start);
            e.moves[n.id].dLen = desiredLen - n.len;
        }
    });
}

bool PianoRollEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        if (!selection.empty())
        {
            deleteSelectedNotes();
            return true;
        }
    }

    const auto mods = key.getModifiers();
    if (!selection.empty() && !mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown())
    {
        // Compare key codes only — operator== also requires matching modifiers.
        if (key.isKeyCode(juce::KeyPress::upKey))    { nudgeSelection(1, 0); return true; }
        if (key.isKeyCode(juce::KeyPress::downKey))  { nudgeSelection(-1, 0); return true; }
        if (key.isKeyCode(juce::KeyPress::leftKey))  { nudgeSelection(0, -divisionSteps); return true; }
        if (key.isKeyCode(juce::KeyPress::rightKey)) { nudgeSelection(0, divisionSteps); return true; }
    }
    return false;
}

void PianoRollEditor::mouseDown(const juce::MouseEvent&)
{
    if (onActivated)
        onActivated();
}

void PianoRollEditor::nudgeSelection(int dPitch, int dStep)
{
    if (selection.empty() || (dPitch == 0 && dStep == 0)) return;
    const auto ids = selection;
    applyEdit([&ids, dPitch, dStep](ClipEdit& e)
    {
        for (int id : ids)
        {
            auto& mv = e.moves[id];
            mv.dPitch += dPitch;
            mv.dStep += dStep;
            if (mv.dPitch == 0 && mv.dStep == 0 && mv.dLen == 0.0)
                e.moves.erase(id);
        }
    });
}

juce::Colour PianoRollEditor::selectionColour() const
{
    // Amber is the one hue the theme-driven note colour rarely lands on; if a
    // theme does pick amber/orange, fall back to teal so selection stays distinct.
    const auto amber = ds::active();
    float dh = std::abs(noteColour.getHue() - amber.getHue());
    dh = juce::jmin(dh, 1.0f - dh);
    if (noteColour.getSaturation() > 0.25f && dh < 0.08f)
        return juce::Colour(0xff2dd4bf);
    return amber.brighter(0.12f);
}

void PianoRollEditor::toggleTrim()
{
    ClipEdit noTrim = edit;
    noTrim.clearTrim();
    const auto preTrim = resolveClip(clip, noTrim);
    const auto toRemove = emptyBars(preTrim.notes, clip.bars);
    emptyBarIndices = toRemove;

    const bool isTrimmed = edit.hasTrim();
    const bool hasNewEmpties = !toRemove.empty() && toRemove != edit.removedBars;

    if (isTrimmed && !hasNewEmpties)
    {
        applyEdit([](ClipEdit& e) { e.clearTrim(); });
        return;
    }
    if (toRemove.empty())
        return;

    const auto scope = selection;
    applyEdit([toRemove, scope](ClipEdit& e)
    {
        e.clearTrim();
        e.removedBars = toRemove;
        e.trimScope = scope;
    });
}

void PianoRollEditor::resetLoopToClip()
{
    setLoopSteps(0.0, juce::jmax(minLoopSteps(), clipSteps()), true);
}

void PianoRollEditor::setLoopSteps(double start, double end, bool notify)
{
    const double minLen = minLoopSteps();
    const double maxEnd = juce::jmax(minLen, clipSteps());
    start = juce::jlimit(0.0, maxEnd - minLen, start);
    end = juce::jlimit(start + minLen, maxEnd, end);
    if (std::abs(start - loopStartStep) < 1.0e-9 && std::abs(end - loopEndStep) < 1.0e-9)
        return;
    loopStartStep = start;
    loopEndStep = end;
    rebuildResolved();
    if (notify)
        notifyLoopChanged();
    timeRuler.repaint();
    rollContent.repaint();
}

void PianoRollEditor::notifyLoopChanged()
{
    if (onLoopChanged)
        onLoopChanged(loopStartStep, loopEndStep);
}

double PianoRollEditor::stepFromContentX(float x) const
{
    const float pps = pxPerStep();
    if (pps <= 0.0f || timeStretch <= 0.0)
        return 0.0;
    return (double) x / ((double) pps * timeStretch);
}

float PianoRollEditor::contentXFromStep(double step) const
{
    return (float) (step * timeStretch) * pxPerStep();
}

int PianoRollEditor::hitLoopHandle(float contentX, float hitPx) const
{
    if (recordingVisual)
        return -1;
    const float xs = contentXFromStep(loopStartStep);
    const float xe = contentXFromStep(loopEndStep);
    if (std::abs(contentX - xs) <= hitPx) return 0;
    if (std::abs(contentX - xe) <= hitPx) return 1;
    return -1;
}

void PianoRollEditor::paintLoopOverlay(juce::Graphics& g, juce::Rectangle<float> clipB,
                                       float top, float bottom) const
{
    if (recordingVisual)
        return;
    const float xs = contentXFromStep(loopStartStep);
    const float xe = contentXFromStep(loopEndStep);
    const float h = bottom - top;

    // Dim outside the loop region.
    g.setColour(juce::Colours::black.withAlpha(0.22f));
    if (xs > clipB.getX())
        g.fillRect(clipB.getX(), top, xs - clipB.getX(), h);
    if (xe < clipB.getRight())
        g.fillRect(xe, top, clipB.getRight() - xe, h);

    // Fill between the handles so the loop reads as a bar, not two lines.
    if (xe > xs)
    {
        g.setColour(colours::accent().withAlpha(0.14f));
        g.fillRect(xs, top, xe - xs, h);
    }

    g.setColour(colours::accent().withAlpha(0.85f));
    g.fillRect(xs - 1.0f, top, 2.0f, h);
    g.fillRect(xe - 1.0f, top, 2.0f, h);
}

void PianoRollEditor::paintTimeRulerLabels(juce::Graphics& g, float viewX,
                                           float width, float height) const
{
    if (!hasClip) return;

    const float pps = pxPerStep();
    if (pps <= 0.0f) return;

    // Output bars: 2× performs the same notes across twice as many measures.
    const int bars = juce::jmax(1, (int) std::lround((double) juce::jmax(1, resolved.bars) * timeStretch));
    const float pxPerBar = (float) kStepsPerBar * pps;
    const float pxPerBeat = pxPerBar / 4.0f;
    const float pxPerDiv = (float) juce::jmax(1, divisionSteps) * pps;
    auto xOf = [&](double outputStep)
    {
        return std::round((float) outputStep * pps) - viewX;
    };
    constexpr float kMinLabelPx = 30.0f;

    // Label resolution scales with how much room each measure has on screen
    // (clip length + zoom), not with the grid picker alone — a 32-bar clip on
    // 1/16 only gets measure numbers; short clips can show beats / divisions.
    enum class Res { EveryNBars, Bars, Beats, Divisions };
    Res res = Res::Bars;
    int barStride = 1;

    if (pxPerBar < kMinLabelPx)
    {
        res = Res::EveryNBars;
        while ((float) barStride * pxPerBar < kMinLabelPx && barStride < 64)
            barStride *= 2;
    }
    else if (bars <= 8 && pxPerBeat >= kMinLabelPx)
    {
        res = (bars <= 4 && pxPerDiv >= kMinLabelPx && divisionSteps < kStepsPerBar)
                  ? Res::Divisions
                  : Res::Beats;
    }
    else if (bars <= 16 && pxPerBeat >= kMinLabelPx * 1.15f)
    {
        res = Res::Beats;
    }

    g.setFont(monoFont(11.0f, true));

    auto drawLabel = [&](float x, const juce::String& text, bool strong)
    {
        g.setColour(strong ? colours::text() : colours::text3());
        g.fillRect(x, height - (strong ? 4.0f : 3.0f), strong ? 1.0f : 0.5f,
                   strong ? 4.0f : 3.0f);
        if (text.isNotEmpty())
            g.drawText(text, juce::Rectangle<float>(x + 3.0f, 1.0f, 40.0f, height - 5.0f),
                       juce::Justification::centredLeft, false);
    };

    if (res == Res::EveryNBars || res == Res::Bars)
    {
        for (int bar = 0; bar <= bars; ++bar)
        {
            if (res == Res::EveryNBars && (bar % barStride) != 0)
                continue;
            const float x = xOf((double) bar * (double) kStepsPerBar);
            if (x < -40.0f || x > width + 4.0f) continue;
            drawLabel(x, bar < bars ? juce::String(bar + 1) : juce::String(), true);
        }
    }
    else if (res == Res::Beats)
    {
        const int totalBeats = bars * 4;
        for (int beat = 0; beat <= totalBeats; ++beat)
        {
            const float x = xOf((double) beat * 4.0); // 4 steps per beat
            if (x < -40.0f || x > width + 4.0f) continue;
            const int bar = beat / 4;
            const int beatInBar = beat % 4;
            const bool isBar = beatInBar == 0;
            const juce::String label = beat < totalBeats
                ? (isBar ? juce::String(bar + 1)
                         : juce::String(bar + 1) + "." + juce::String(beatInBar + 1))
                : juce::String();
            drawLabel(x, label, isBar);
        }
    }
    else // Divisions
    {
        const int div = juce::jmax(1, divisionSteps);
        const int total = (int) std::lround((double) bars * (double) kStepsPerBar);
        for (int s = 0; s <= total; s += div)
        {
            const float x = xOf((double) s);
            if (x < -40.0f || x > width + 4.0f) continue;
            const int bar = s / kStepsPerBar;
            const int stepInBar = s % kStepsPerBar;
            const bool isBar = stepInBar == 0;
            const bool isBeat = (stepInBar % 4) == 0;
            juce::String label;
            if (s < total)
            {
                if (isBar)
                    label = juce::String(bar + 1);
                else if (isBeat)
                    label = juce::String(bar + 1) + "." + juce::String(stepInBar / 4 + 1);
            }
            drawLabel(x, label, isBar);
        }
    }

    if (recordingVisual)
        return;

    // Loop handles on the ruler.
    const float xs = contentXFromStep(loopStartStep) - viewX;
    const float xe = contentXFromStep(loopEndStep) - viewX;
    g.setColour(colours::accent());
    auto drawHandle = [&](float x)
    {
        juce::Path tri;
        tri.addTriangle(x - 5.0f, 2.0f, x + 5.0f, 2.0f, x, height - 1.0f);
        g.fillPath(tri);
    };
    drawHandle(xs);
    drawHandle(xe);
}

void PianoRollEditor::selectPitch(int pitch, bool additive)
{
    if (!additive)
        selection.clear();
    // Match against the notes as painted (grooved / scale-refit pitches).
    for (const auto& n : grooved)
        if (n.pitch == pitch)
            selection.insert(n.id);
    grabKeyboardFocus();
    notifySelectionChanged();
}

// ── row geometry ─────────────────────────────────────────────────────────────

int PianoRollEditor::rowForPitch(int pitch) const
{
    if (!rowsCollapsed())
    {
        if (pitchWindowActive)
        {
            const int p = juce::jlimit(pitchWindowLo, pitchWindowHi, pitch);
            return pitchWindowHi - p;
        }
        return 127 - juce::jlimit(0, 127, pitch);
    }
    if (foldPitches.empty())
        return 0;
    // Nearest note-bearing / scale row (exact for resolved pitches).
    auto it = std::lower_bound(foldPitches.begin(), foldPitches.end(), pitch);
    if (it == foldPitches.end()) --it;
    const int idx = (int) std::distance(foldPitches.begin(), it);
    return (int) foldPitches.size() - 1 - idx;
}

int PianoRollEditor::pitchForRow(int row) const
{
    if (!rowsCollapsed())
    {
        if (pitchWindowActive)
            return juce::jlimit(pitchWindowLo, pitchWindowHi,
                                pitchWindowHi - juce::jlimit(0, numRows() - 1, row));
        return 127 - juce::jlimit(0, 127, row);
    }
    if (foldPitches.empty())
        return 60;
    const int idx = juce::jlimit(0, (int) foldPitches.size() - 1,
                                 (int) foldPitches.size() - 1 - row);
    return foldPitches[(size_t) idx];
}

juce::Rectangle<float> PianoRollEditor::noteRect(const RollNote& n, int rowOffset,
                                                 double stepOffset, double lenOffset) const
{
    const float pps = pxPerStep();
    const int row = juce::jlimit(0, numRows() - 1, rowForPitch(n.pitch) + rowOffset);
    return { (float) ((n.start + stepOffset) * timeStretch) * pps,
             (float) row * effRowH(),
             juce::jmax(3.0f, (float) ((n.len + lenOffset) * timeStretch) * pps - 1.0f),
             juce::jmax(3.0f, effRowH() - 1.0f) };
}

const RollNote* PianoRollEditor::noteAt(juce::Point<float> pos) const
{
    for (auto it = grooved.rbegin(); it != grooved.rend(); ++it)
        if (noteRect(*it).contains(pos))
            return &(*it);
    return nullptr;
}

bool PianoRollEditor::onNoteRightEdge(const RollNote& n, juce::Point<float> pos) const
{
    const auto r = noteRect(n);
    if (!r.contains(pos))
        return false;
    const float zone = juce::jlimit(2.0f, 6.0f, r.getWidth() * 0.4f);
    return pos.x >= r.getRight() - zone;
}

double PianoRollEditor::clampedLenDelta(const RollNote& n, double dLen) const
{
    const double minLen = juce::jmin(1.0, n.len);
    const double maxLen = juce::jmax(n.len, clipSteps() - n.start);
    return juce::jlimit(minLen - n.len, maxLen - n.len, dLen);
}

void PianoRollEditor::computePxPerStepBase()
{
    // Prefer the viewport's laid-out width; fall back to the editor body so we
    // never compute a tiny pps before the first real layout (which looks condensed).
    int visW = rollViewport.getMaximumVisibleWidth();
    if (visW < 32)
        visW = juce::jmax(60, getWidth() - gutterW - 8);
    visW = juce::jmax(60, visW);

    const int clipBars = juce::jmax(1, resolved.bars);
    // Clip (≤0 legacy / -1): fit the source clip. Otherwise fit exactly N source
    // bars. Time stretch is not folded in, so 2× lengthens the roll instead of
    // squeezing the longer clip back into the same window.
    const int bars = (visibleBarsZoom <= 0) ? clipBars : juce::jmax(1, visibleBarsZoom);
    const double visualSteps = (double) bars * (double) kStepsPerBar;
    pxPerStepBase = juce::jmax(0.25f, (float) ((double) visW / juce::jmax(1.0, visualSteps)));
}

void PianoRollEditor::updateRollSize()
{
    int visW = rollViewport.getMaximumVisibleWidth();
    if (visW < 32)
        visW = juce::jmax(1, getWidth() - gutterW - 8);
    visW = juce::jmax(1, visW);
    const int visH = juce::jmax(1, rollViewport.getMaximumVisibleHeight());

    // Content width tracks the clip at the current zoom (musical steps * stretch * pps).
    const double clipVisualSteps = (double) juce::jmax(1, resolved.bars)
                                 * (double) kStepsPerBar
                                 * juce::jmax(0.25, timeStretch);
    const int contentW = (int) std::ceil(clipVisualSteps * (double) pxPerStep());
    const int w = juce::jmax(contentW, visW);
    const int h = juce::jmax((int) std::ceil((float) numRows() * effRowH()), visH);
    rollContent.setSize(w, h);
    gutter.repaint();
    velocityLane.repaint();
}

int PianoRollEditor::barsZoomPopupIndex() const
{
    for (int i = 0; i < (int) (sizeof(kBarsZoomChoices) / sizeof(kBarsZoomChoices[0])); ++i)
        if (kBarsZoomChoices[i] == visibleBarsZoom)
            return i;
    return 0; // Clip
}

int PianoRollEditor::divisionPopupIndex() const
{
    for (int i = 0; i < (int) (sizeof(kDivisionChoices) / sizeof(kDivisionChoices[0])); ++i)
        if (kDivisionChoices[i] == divisionSteps)
            return i;
    return 2; // 1/4
}

void PianoRollEditor::applyBarsZoomFromPopup()
{
    const int idx = juce::jlimit(0, (int) (sizeof(kBarsZoomChoices) / sizeof(kBarsZoomChoices[0])) - 1,
                                 barsZoomPopup.getIndex());
    visibleBarsZoom = kBarsZoomChoices[idx];
    zoomX = 1.0f; // dropdown defines the fit; discard pinch/scroll zoom
    if (visibleBarsZoom < 0)
    {
        zoomToClip();
        return;
    }
    computePxPerStepBase();
    updateRollSize();
    rollContent.repaint();
    timeRuler.repaint();
    velocityLane.repaint();
}

void PianoRollEditor::applyDivisionFromPopup()
{
    const int idx = juce::jlimit(0, (int) (sizeof(kDivisionChoices) / sizeof(kDivisionChoices[0])) - 1,
                                 divisionPopup.getIndex());
    divisionSteps = kDivisionChoices[idx];
    rollContent.repaint();
    timeRuler.repaint();
}

int PianoRollEditor::velocityForNote(const RollNote& n) const
{
    if (auto it = edit.velocities.find(n.id); it != edit.velocities.end())
        return it->second;
    return juce::jlimit(1, 127, (int) std::lround(effectiveVelocity(n, groove) * 127.0));
}

const RollNote* PianoRollEditor::noteAtVelocityX(float laneX) const
{
    const float viewX = (float) rollViewport.getViewPositionX();
    const float pps = pxPerStep();
    const RollNote* best = nullptr;
    float bestDist = 1.0e9f;
    for (const auto& n : grooved)
    {
        const float nx = (float) gutterW + contentXFromStep(n.start) - viewX;
        const float nw = juce::jmax(4.0f, (float) (n.len * timeStretch) * pps);
        if (laneX < nx - 3.0f || laneX > nx + nw + 3.0f) continue;
        const float cx = nx + nw * 0.5f;
        const float d = std::abs(laneX - cx);
        if (d < bestDist)
        {
            bestDist = d;
            best = &n;
        }
    }
    return best;
}

void PianoRollEditor::setVelocityFromLaneY(int noteId, float laneY)
{
    const int laneTop = VelocityLane::headerH;
    const int laneH = VelocityLane::laneH;
    const float t = 1.0f - juce::jlimit(0.0f, 1.0f, (laneY - (float) laneTop) / (float) laneH);
    const int vel = juce::jlimit(1, 127, (int) std::lround(t * 127.0));
    applyEdit([noteId, vel](ClipEdit& e) { e.velocities[noteId] = vel; });
    velocityLane.repaint();
}

void PianoRollEditor::scrollToContent()
{
    zoomToClip();
}

void PianoRollEditor::zoomToClip()
{
    if (!hasClip)
        return;

    // Horizontal: fit the full clip width (Zoom → Clip).
    visibleBarsZoom = -1;
    zoomX = 1.0f;
    barsZoomPopup.setIndex(0, juce::dontSendNotification);
    computePxPerStepBase();

    const int visH = rollViewport.getMaximumVisibleHeight();
    if (visH < 32)
    {
        pendingScrollToContent = true;
        updateRollSize();
        return;
    }

    // Pitch span of the notes that are actually painted (scale view hides the rest).
    const int scaleRoot = edit.root >= 0 ? edit.root : clip.root;
    const bool filterScale = scaleFiltered && scaleRoot >= 0;
    int loN = 127, hiN = 0;
    for (const auto& n : grooved)
    {
        if (filterScale && !pitchInScale(n.pitch, scaleRoot, edit.mode))
            continue;
        loN = juce::jmin(loN, n.pitch);
        hiN = juce::jmax(hiN, n.pitch);
    }
    if (loN > hiN)
    {
        if (rowsCollapsed() && !foldPitches.empty())
        {
            loN = foldPitches.front();
            hiN = foldPitches.back();
        }
        else
            loN = hiN = 60;
    }

    if (rowsCollapsed())
    {
        // Folded / scale view: keep only the rows from one row below the lowest
        // note to one row above the highest. A missing neighbour row (fold has
        // only note-bearing pitches) is padded with the adjacent semitone.
        auto lowIt = std::lower_bound(foldPitches.begin(), foldPitches.end(), loN);
        auto highIt = std::upper_bound(foldPitches.begin(), foldPitches.end(), hiN);
        std::set<int> kept(lowIt, highIt);
        kept.insert(loN);
        kept.insert(hiN);
        if (lowIt != foldPitches.begin())
            kept.insert(*std::prev(lowIt));
        else
            kept.insert(juce::jmax(0, loN - 1));
        if (highIt != foldPitches.end())
            kept.insert(*highIt);
        else
            kept.insert(juce::jmin(127, hiN + 1));
        foldPitches.assign(kept.begin(), kept.end());

        // Folded rows are drawn at 2x rowH, so halve it to fit the viewport.
        const int lanes = juce::jmax(1, (int) foldPitches.size());
        rowH = juce::jmax(kMinRowH, (float) visH / (float) lanes * 0.5f);
        pitchWindowActive = false;
        updateRollSize();
        rollViewport.setViewPosition(0, 0);
    }
    else
    {
        // One row above the top note and one below the lowest. A span under
        // one octave expands to twelve semitones, centered on the notes.
        int viewLo = juce::jmax(0, loN - 1);
        int viewHi = juce::jmin(127, hiN + 1);
        if (viewHi - viewLo < 12)
        {
            const int center = (loN + hiN) / 2;
            viewLo = juce::jlimit(0, 115, center - 6);
            viewHi = juce::jmin(127, viewLo + 12);
            if (viewHi - viewLo < 12)
                viewLo = juce::jmax(0, viewHi - 12);
        }
        const int lanes = juce::jmax(1, viewHi - viewLo + 1);
        rowH = juce::jmax(kMinRowH, (float) visH / (float) lanes);
        pitchWindowLo = viewLo;
        pitchWindowHi = viewHi;
        pitchWindowActive = true;
        updateRollSize();
        rollViewport.setViewPosition(0, 0);
    }

    pendingScrollToContent = false;
    rollContent.repaint();
    gutter.repaint();
    timeRuler.repaint();
    velocityLane.repaint();
}

void PianoRollEditor::zoomXAround(float factor, float contentX)
{
    const float pps = pxPerStep();
    const float anchorStep = contentX / pps;
    const float cursorInView = contentX - (float) rollViewport.getViewPositionX();

    zoomX = juce::jlimit(1.0f, kMaxZoomX, zoomX * factor);
    updateRollSize();

    rollViewport.setViewPosition(
        (int) std::round(anchorStep * pxPerStep() - cursorInView),
        rollViewport.getViewPositionY());
    rollContent.repaint();
}

void PianoRollEditor::zoomRowsAround(float factor, float contentY)
{
    // Manual vertical zoom leaves clip-fit mode so the full keyboard is available.
    const int anchorPitch = pitchForRow((int) std::floor(contentY / effRowH()));
    if (pitchWindowActive)
    {
        pitchWindowActive = false;
        pitchWindowLo = 0;
        pitchWindowHi = 127;
    }
    const float cursorInView = contentY - (float) rollViewport.getViewPositionY();

    const int visH = juce::jmax(32, rollViewport.getMaximumVisibleHeight());
    // Most zoomed-in: exactly one octave fills the viewport.
    const float maxRowH = rowsCollapsed() ? ((float) visH / 12.0f) * 0.5f : ((float) visH / 12.0f);
    rowH = juce::jlimit(kMinRowH, juce::jmin(kMaxRowH, maxRowH), rowH * factor);
    updateRollSize();

    const float newY = (float) rowForPitch(anchorPitch) * effRowH() - cursorInView;
    rollViewport.setViewPosition(
        rollViewport.getViewPositionX(),
        (int) std::round(newY));
    rollContent.repaint();
}

void PianoRollEditor::commitNoteDrag()
{
    auto& rc = rollContent;
    if (rc.dragDRows == 0 && rc.dragDStep == 0)
        return;

    std::vector<int> ids;
    if (selection.count(rc.dragNoteId) > 0)
        ids.assign(selection.begin(), selection.end());
    else
        ids.push_back(rc.dragNoteId);

    // Per-note pitch delta: rows map 1:1 to semitones unfolded, and to the
    // note-bearing rows when folded (Live-style fold drag).
    std::map<int, int> pitchDelta;
    for (int id : ids)
        for (const auto& n : resolved.notes)
            if (n.id == id)
            {
                const int row = juce::jlimit(0, numRows() - 1, rowForPitch(n.pitch) + rc.dragDRows);
                pitchDelta[id] = pitchForRow(row) - n.pitch;
                break;
            }

    const int dStep = rc.dragDStep;
    applyEdit([&pitchDelta, dStep](ClipEdit& e)
    {
        for (const auto& [id, dPitch] : pitchDelta)
        {
            auto& mv = e.moves[id];
            mv.dPitch += dPitch;
            mv.dStep += dStep;
            if (mv.dPitch == 0 && mv.dStep == 0 && mv.dLen == 0.0)
                e.moves.erase(id);
        }
    });
}

void PianoRollEditor::commitNoteResize()
{
    auto& rc = rollContent;
    if (rc.dragDLen == 0.0)
        return;

    std::vector<int> ids;
    if (selection.count(rc.dragNoteId) > 0)
        ids.assign(selection.begin(), selection.end());
    else
        ids.push_back(rc.dragNoteId);

    // Same clamp as the live preview, taken from the notes as painted.
    std::map<int, double> lenDelta;
    for (int id : ids)
        for (const auto& n : grooved)
            if (n.id == id)
            {
                lenDelta[id] = clampedLenDelta(n, rc.dragDLen);
                break;
            }

    applyEdit([&lenDelta](ClipEdit& e)
    {
        for (const auto& [id, dLen] : lenDelta)
        {
            if (dLen == 0.0)
                continue;
            auto& mv = e.moves[id];
            mv.dLen += dLen;
            if (std::abs(mv.dLen) < 1.0e-6)
                mv.dLen = 0.0;
            if (mv.dPitch == 0 && mv.dStep == 0 && mv.dLen == 0.0)
                e.moves.erase(id);
        }
    });
}

// ── layout / paint ───────────────────────────────────────────────────────────

void PianoRollEditor::resized()
{
    auto r = getLocalBounds();

    btnRevert.setVisible(false);
    btnLock.setVisible(false);
    octaveStepper.setVisible(false);
    rootPicker.setVisible(false);
    modePicker.setVisible(false);
    fitSwitch.setVisible(false);
    mapSwitch.setVisible(false);
    scalePanel.setVisible(false);
    btnZoomIn.setVisible(false);
    btnZoomOut.setVisible(false);
    selBadge.setVisible(false);

    titleBounds = r.removeFromTop(toolbarHeight()).reduced(8, 0);
    layoutHeaderTools();

    // The note view gives up height first so the velocity header + lane stay on screen.
    const int laneH = juce::jmin(r.getHeight(),
                                 velocityOpen ? VelocityLane::headerH + VelocityLane::laneH
                                              : VelocityLane::headerH);
    velocityLane.setBounds(r.removeFromBottom(laneH));

    auto rollArea = r;
    auto rulerRow = rollArea.removeFromTop(rulerH);
    gutter.setBounds(rollArea.removeFromLeft(gutterW));
    timeRuler.setBounds(rulerRow.withTrimmedLeft(gutterW));
    rollViewport.setBounds(rollArea);
    computePxPerStepBase();
    updateRollSize();
    if (pendingScrollToContent)
        scrollToContent();
}

void PianoRollEditor::layoutScaleControls(juce::Rectangle<int> strip)
{
    octaveStepper.setVisible(true);
    rootPicker.setVisible(true);
    modePicker.setVisible(true);
    fitSwitch.setVisible(true);
    mapSwitch.setVisible(true);

    octaveStepper.setBounds(strip.removeFromLeft(80).withSizeKeepingCentre(80, 26));
    strip.removeFromLeft(6);
    rootPicker.setBounds(strip.removeFromLeft(96).withSizeKeepingCentre(96, 26));
    strip.removeFromLeft(4);
    modePicker.setBounds(strip.removeFromLeft(118).withSizeKeepingCentre(118, 26));
    strip.removeFromLeft(10);
    const int secondaryW = juce::jmax(0, strip.getWidth());
    const int fitW = juce::jmin(fitSwitch.idealWidth(), secondaryW / 2);
    fitSwitch.setBounds(strip.removeFromLeft(fitW));
    strip.removeFromLeft(8);
    mapSwitch.setBounds(strip.removeFromLeft(juce::jmin(mapSwitch.idealWidth(), strip.getWidth())));
}

void PianoRollEditor::paint(juce::Graphics& g)
{
    g.setColour(ds::surface100());
    g.fillRect(getLocalBounds());
    g.setColour(ds::bg());
    g.fillRect(0, 0, getWidth(), toolbarHeight());
    g.setColour(ds::line());
    g.fillRect(0, toolbarHeight() - 1, getWidth(), 1);

    if (recordingVisual)
    {
        const juce::String status = "Recording " + juce::String::fromUTF8("\u00b7")
                                  + " bar " + juce::String((int) (playheadStep / kStepsPerBar) + 1);
        const auto sf = uiFontFixed(11.0f, false);
        const int sw = (int) std::ceil(juce::GlyphArrangement::getStringWidth(sf, status)) + 1;
        auto right = getLocalBounds().removeFromTop(toolbarHeight()).reduced(8, 0);
        auto sb = right.removeFromRight(juce::jmin(right.getWidth() / 3, sw));
        g.setColour(ds::record());
        g.setFont(sf);
        g.drawText(status, sb, juce::Justification::centredLeft, true);
    }

    if (!zoomLabelBounds.isEmpty())
    {
        g.setFont(uiFontFixed(11.0f, false));
        g.setColour(ds::inkMuted());
        g.drawText("View", zoomLabelBounds, juce::Justification::centredLeft, false);
    }
    if (!gridLabelBounds.isEmpty())
    {
        g.setFont(uiFontFixed(11.0f, false));
        g.setColour(ds::inkMuted());
        g.drawText("Grid", gridLabelBounds, juce::Justification::centredLeft, false);
    }
}

void PianoRollEditor::layoutHeaderTools()
{
    // Header: Fold · Scale · Fit ······ View [length] · Grid [division]
    auto bar = titleBounds;
    const int ctrlH = metrics::chromeIconButton();
    btnFold.setVisible(true);
    btnScale.setVisible(true);
    btnFit.setVisible(true);
    barsZoomPopup.setVisible(true);
    divisionPopup.setVisible(true);
    btnRevertNotes.setVisible(false);
    zoomLabelBounds = gridLabelBounds = {};

    auto placeLeft = [&bar, ctrlH](juce::Component& c, int w)
    {
        c.setBounds(bar.removeFromLeft(w).withSizeKeepingCentre(w, ctrlH));
        bar.removeFromLeft(4);
    };
    auto placeRight = [&bar, ctrlH](juce::Component& c, int w)
    {
        c.setBounds(bar.removeFromRight(w).withSizeKeepingCentre(w, ctrlH));
        bar.removeFromRight(4);
    };

    placeLeft(btnFold, btnFold.idealWidth());
    placeLeft(btnScale, btnScale.idealWidth());
    placeLeft(btnFit, btnFit.idealWidth());
    bar.removeFromLeft(8);

    const int divW = juce::jmax(72, divisionPopup.idealWidth());
    placeRight(divisionPopup, divW);
    gridLabelBounds = bar.removeFromRight(28);
    bar.removeFromRight(8);

    const int zoomW = juce::jmax(84, barsZoomPopup.idealWidth());
    const int labelW = 32;
    auto tools = bar.removeFromRight(labelW + 4 + zoomW);
    zoomLabelBounds = tools.removeFromLeft(labelW);
    tools.removeFromLeft(4);
    barsZoomPopup.setBounds(tools.withSizeKeepingCentre(zoomW, ctrlH));
    titleBounds = bar; // leftover header space
}

void PianoRollEditor::setInputMode(bool isInput, const juce::String& subtitle)
{
    if (inputMode == isInput && inputSub == subtitle)
        return;
    inputMode = isInput;
    inputSub = subtitle;
    resized();
    repaint();
}

bool PianoRollEditor::hasNoteEdits() const
{
    return !edit.moves.empty() || !edit.velocities.empty() || !edit.deleted.empty();
}

void PianoRollEditor::revertNoteEdits()
{
    if (!hasNoteEdits())
        return;
    edit.moves.clear();
    edit.velocities.clear();
    edit.deleted.clear();
    selection.clear();
    rebuildResolved();
    refreshControls();
    rollContent.repaint();
    velocityLane.repaint();
    if (onEditChanged)
        onEditChanged(edit);
}

void PianoRollEditor::paintOverChildren(juce::Graphics& g)
{
    if (!hasClip && emptyHint.isNotEmpty())
    {
        auto area = rollViewport.getBounds();
        g.setColour(ds::inkMuted());
        g.setFont(uiFontFixed(12.0f, false));
        g.drawFittedText(emptyHint, area.reduced(24), juce::Justification::centred, 2);
    }
    g.setColour(colours::line());
    g.fillRect(0, 0, 1, getHeight());
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

// ── RollContent ──────────────────────────────────────────────────────────────

void PianoRollEditor::RollContent::paint(juce::Graphics& g)
{
    auto& ed = owner;

    g.fillAll(colours::rollBg());

    const float pps = ed.pxPerStep();
    const auto clipB = g.getClipBounds().toFloat();

    // Key rows: neutral gray, black keys a step darker, so the note colour stays the one that reads.
    const int firstRow = juce::jmax(0, (int) std::floor(clipB.getY() / ed.effRowH()));
    const int lastRow = juce::jmin(ed.numRows() - 1, (int) std::ceil(clipB.getBottom() / ed.effRowH()));
    for (int row = firstRow; row <= lastRow; ++row)
    {
        const float y = (float) row * ed.effRowH();
        const int pitch = ed.pitchForRow(row);
        if (isBlackKeyPitch(pitch))
        {
            g.setColour(colours::rollShade());
            g.fillRect(clipB.getX(), y, clipB.getWidth(), ed.effRowH());
        }
        if (ed.hasClip && !ed.edit.isNoteFilterEnabled(pitch))
        {
            g.setColour(ds::trk().withAlpha(usesDarkAppearance() ? 0.50f : 0.38f));
            g.fillRect(clipB.getX(), y, clipB.getWidth(), ed.effRowH());
        }
        if (pitch % 12 == 0)
        {
            // Octave line under every C (the B|C boundary).
            g.setColour(ds::line());
            g.fillRect(clipB.getX(), y + ed.effRowH() - 1.0f, clipB.getWidth(), 1.0f);
        }
        else
        {
            g.setColour(colours::rollRowline());
            g.fillRect(clipB.getX(), y + ed.effRowH() - 0.5f, clipB.getWidth(), 0.5f);
        }
    }

    // Vertical grid on the output timeline. Snapped to whole pixels and inked
    // against the gray key row so a fractional x or a faint theme line cannot
    // drop out toward the right of the roll.
    {
        const float stepPx = pps;
        const double outSpan = (double) juce::jmax(1, ed.resolved.bars)
                             * (double) kStepsPerBar
                             * juce::jmax(0.25, ed.timeStretch);
        const int covered = stepPx > 0.2f
            ? (int) std::ceil((double) getWidth() / (double) stepPx)
            : 0;
        const int last = juce::jmax((int) std::ceil(outSpan), covered);
        const int div = juce::jmax(1, ed.divisionSteps);
        const auto ink = contrastLineOn(colours::rollBg());
        for (int s = 0; s <= last; ++s)
        {
            const bool isBar = (s % kStepsPerBar) == 0;
            const bool isBeat = (s % 4) == 0;
            const bool isDiv = (s % div) == 0;
            if (!isBar && !isBeat && !isDiv) continue;
            const float x = std::round((float) s * stepPx);
            if (x < clipB.getX() - 2.0f || x > clipB.getRight() + 2.0f) continue;
            if (isBar)
            {
                g.setColour(ink.withAlpha(0.95f));
                g.fillRect(x, clipB.getY(), 2.0f, clipB.getHeight());
            }
            else if (isBeat)
            {
                g.setColour(ink.withAlpha(0.70f));
                g.fillRect(x, clipB.getY(), 1.0f, clipB.getHeight());
            }
            else
            {
                g.setColour(ink.withAlpha(0.45f));
                g.fillRect(x, clipB.getY(), 1.0f, clipB.getHeight());
            }
        }
    }

    // Notes use the clip kind colour. They sit on the grid so the lines stay
    // visible in the gaps.
    const bool draggingNotes = drag == Drag::Note;
    const bool resizingNotes = drag == Drag::NoteResize;
    const int scaleRoot = ed.edit.root >= 0 ? ed.edit.root : ed.clip.root;
    for (const auto& n : ed.grooved)
    {
        if (ed.scaleFiltered && scaleRoot >= 0
            && !pitchInScale(n.pitch, scaleRoot, ed.edit.mode))
            continue;
        const bool isSelected = ed.selection.count(n.id) > 0;
        const bool inDrag = draggingNotes
            && (n.id == dragNoteId || (ed.selection.count(dragNoteId) > 0 && isSelected));
        const bool inResize = resizingNotes
            && (n.id == dragNoteId || (ed.selection.count(dragNoteId) > 0 && isSelected));
        auto r = ed.noteRect(n, inDrag ? dragDRows : 0, inDrag ? (double) dragDStep : 0.0,
                             inResize ? ed.clampedLenDelta(n, dragDLen) : 0.0);
        if (!r.intersects(clipB)) continue;

        const double v = effectiveVelocity(n, ed.groove);
        // Low velocity → lighter fill; full velocity keeps the theme note colour.
        const auto base = isSelected ? ed.selectionColour() : ed.noteColour;
        juce::Colour fill = (n.moved || inDrag || inResize) ? base.brighter(0.12f) : base;
        if (!isSelected)
            fill = fill.interpolatedWith(ds::surface000(), (float) (1.0 - v) * 0.72f);
        auto nr = r.reduced(0.5f, 0.5f);
        const float rad = juce::jmin(3.0f, nr.getHeight() * 0.3f);
        const float a = isSelected ? 1.0f : (float) (0.78 + 0.22 * v);
        {
            juce::Path path;
            path.addRoundedRectangle(nr, rad);
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(path);
            g.setColour(fill.withAlpha(a));
            g.fillRect(nr);
            g.setColour(fill.brighter(0.22f).withAlpha(a * 0.35f));
            g.fillRect(nr.withTrimmedBottom(nr.getHeight() * 0.45f));
        }
        g.setColour(fill.darker(0.55f).withAlpha(0.9f));
        g.drawRoundedRectangle(nr.reduced(0.5f), rad, 1.0f);
    }

    // Marquee: border only, so notes under the drag stay readable.
    if (drag == Drag::Marquee)
    {
        g.setColour(colours::accentLine());
        g.drawRect(marquee, 1.0f);
    }

    if (ed.hasClip)
        ed.paintLoopOverlay(g, clipB, clipB.getY(), clipB.getBottom());

    if (ed.playing)
    {
        g.setColour(ds::play());
        g.fillRect(std::round((float) (ed.playheadStep * ed.timeStretch) * pps) - 1.0f,
                   clipB.getY(), 2.0f, clipB.getHeight());
    }
}

void PianoRollEditor::RollContent::mouseDown(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (!ed.hasClip) return;

    dragStart = e.position;
    dragDRows = 0;
    dragDStep = 0;

    if (e.mods.isMiddleButtonDown())
    {
        drag = Drag::Pan;
        panStartView = ed.rollViewport.getViewPosition();
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }

    // A note's right edge wins over a loop handle sitting on it (the ruler still
    // reaches the handle); everywhere else the loop handles take priority.
    const auto* hit = ed.noteAt(e.position);
    const bool onEdge = hit != nullptr && ed.onNoteRightEdge(*hit, e.position);

    if (const int handle = ed.hitLoopHandle(e.position.x); handle >= 0 && !onEdge)
    {
        drag = handle == 0 ? Drag::LoopStart : Drag::LoopEnd;
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        return;
    }

    if (const auto* n = hit)
    {
        dragNoteId = n->id;
        dragDLen = 0.0;
        drag = onEdge ? Drag::NoteResize : Drag::Note;
        if (onEdge)
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        const auto before = ed.selection;
        if (e.mods.isShiftDown())
        {
            if (!ed.selection.insert(n->id).second)
                ed.selection.erase(n->id);
        }
        else if (ed.selection.count(n->id) == 0)
        {
            ed.selection.clear();
            ed.selection.insert(n->id);
        }
        if (ed.selection != before)
            ed.notifySelectionChanged();
        else
        {
            ed.refreshControls();
            repaint();
            ed.velocityLane.repaint();
        }
        return;
    }

    drag = Drag::Marquee;
    marqueeAdditive = e.mods.isShiftDown();
    marquee = juce::Rectangle<float>(dragStart, dragStart);
    if (!marqueeAdditive)
        ed.selection.clear();
    ed.refreshControls();
    repaint();
}

void PianoRollEditor::RollContent::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (!ed.hasClip || ed.recordingVisual)
        return;
    // Double-click the loop fill (between the handles) to select in-loop notes.
    if (ed.hitLoopHandle(e.position.x) >= 0)
        return;
    const float xs = ed.contentXFromStep(ed.loopStartStep);
    const float xe = ed.contentXFromStep(ed.loopEndStep);
    if (e.position.x < xs || e.position.x > xe)
        return;
    if (ed.noteAt(e.position) != nullptr)
        return;
    ed.selectNotesInLoop();
}

void PianoRollEditor::RollContent::mouseDrag(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (drag == Drag::Pan)
    {
        const auto d = e.getOffsetFromDragStart();
        ed.rollViewport.setViewPosition(panStartView.x - d.x, panStartView.y - d.y);
        return;
    }
    if (drag == Drag::LoopStart || drag == Drag::LoopEnd)
    {
        const double step = ed.stepFromContentX(e.position.x);
        // Live-update the processor so the audible loop follows the handles.
        if (drag == Drag::LoopStart)
            ed.setLoopSteps(step, ed.loopEndStep, true);
        else
            ed.setLoopSteps(ed.loopStartStep, step, true);
        return;
    }
    if (drag == Drag::Note)
    {
        const float dx = e.position.x - dragStart.x;
        const float dy = e.position.y - dragStart.y;
        const int div = juce::jmax(1, ed.divisionSteps);
        // Account for time-stretch so drag distance matches visual grid.
        const float stepPx = ed.pxPerStep() * (float) ed.timeStretch;
        const int stepsMoved = (int) std::round(dx / juce::jmax(0.01f, stepPx) / (float) div) * div;
        const int rowsMoved = (int) std::round(dy / ed.effRowH());
        if (stepsMoved != dragDStep || rowsMoved != dragDRows)
        {
            dragDStep = stepsMoved;
            dragDRows = rowsMoved;
            repaint();
        }
        return;
    }
    if (drag == Drag::NoteResize)
    {
        const float dx = e.position.x - dragStart.x;
        const int div = juce::jmax(1, ed.divisionSteps);
        const float stepPx = ed.pxPerStep() * (float) ed.timeStretch;
        const double dLen = (double) ((int) std::round(dx / juce::jmax(0.01f, stepPx) / (float) div) * div);
        if (dLen != dragDLen)
        {
            dragDLen = dLen;
            repaint();
        }
        return;
    }
    if (drag == Drag::Marquee)
    {
        marquee = juce::Rectangle<float>(dragStart, e.position);
        repaint();
    }
}

void PianoRollEditor::RollContent::mouseMove(const juce::MouseEvent& e)
{
    // Resize cursor over a note's right edge (drag lengthens / shortens it).
    auto& ed = owner;
    const auto* n = ed.hasClip ? ed.noteAt(e.position) : nullptr;
    const bool edge = n != nullptr && ed.onNoteRightEdge(*n, e.position);
    setMouseCursor(edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void PianoRollEditor::RollContent::mouseUp(const juce::MouseEvent&)
{
    auto& ed = owner;
    if (drag == Drag::LoopStart || drag == Drag::LoopEnd)
    {
        const double div = (double) juce::jmax(1, ed.divisionSteps);
        auto snap = [div](double s) { return std::round(s / div) * div; };
        if (drag == Drag::LoopStart)
            ed.setLoopSteps(snap(ed.loopStartStep), ed.loopEndStep, true);
        else
            ed.setLoopSteps(ed.loopStartStep, snap(ed.loopEndStep), true);
    }
    else if (drag == Drag::Note)
    {
        ed.commitNoteDrag();
        dragNoteId = -1;
    }
    else if (drag == Drag::NoteResize)
    {
        ed.commitNoteResize();
        dragNoteId = -1;
    }
    else if (drag == Drag::Marquee)
    {
        if (marquee.getWidth() > 2.0f || marquee.getHeight() > 2.0f)
        {
            if (!marqueeAdditive)
                ed.selection.clear();
            for (const auto& n : ed.grooved)
                if (ed.noteRect(n).intersects(marquee))
                    ed.selection.insert(n.id);
        }
        ed.notifySelectionChanged();
    }
    drag = Drag::None;
    dragDRows = dragDStep = 0;
    dragDLen = 0.0;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
}

void PianoRollEditor::RollContent::mouseWheelMove(const juce::MouseEvent& e,
                                                  const juce::MouseWheelDetails& wheel)
{
    // ⌘/ctrl+wheel = horizontal zoom toward the cursor; alt+wheel = vertical
    // zoom. Anything else bubbles to the viewport, which pans both axes
    // (trackpad two-finger scrolling).
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        const float factor = 1.0f + juce::jlimit(-0.4f, 0.4f, wheel.deltaY * 2.2f);
        owner.zoomXAround(factor, e.position.x);
        return;
    }
    if (e.mods.isAltDown())
    {
        const float factor = 1.0f + juce::jlimit(-0.4f, 0.4f, wheel.deltaY * 2.2f);
        owner.zoomRowsAround(factor, e.position.y);
        return;
    }
    juce::Component::mouseWheelMove(e, wheel);
}

void PianoRollEditor::RollContent::mouseMagnify(const juce::MouseEvent& e, float scaleFactor)
{
    // Trackpad pinch: zoom time toward the cursor (Live/Logic feel).
    owner.zoomXAround(scaleFactor, e.position.x);
}

// ── TimeRuler ────────────────────────────────────────────────────────────────

void PianoRollEditor::TimeRuler::paint(juce::Graphics& g)
{
    auto& ed = owner;
    g.fillAll(colours::panel());
    g.setColour(colours::line());
    g.fillRect(getLocalBounds().removeFromBottom(1));

    if (!ed.hasClip) return;

    const float viewX = (float) ed.rollViewport.getViewPositionX();
    ed.paintTimeRulerLabels(g, viewX, (float) getWidth(), (float) getHeight());

    // Playhead marker: a play-colour triangle pointing into the roll.
    if (ed.playing)
    {
        const float x = ed.contentXFromStep(ed.playheadStep) - viewX;
        const float hgt = (float) getHeight();
        juce::Path tri;
        tri.addTriangle(x - 6.0f, hgt - 9.0f, x + 6.0f, hgt - 9.0f, x, hgt);
        g.setColour(ds::play());
        g.fillPath(tri);
    }
}

void PianoRollEditor::TimeRuler::mouseDown(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (!ed.hasClip) return;
    const float contentX = e.position.x + (float) ed.rollViewport.getViewPositionX();
    if (const int handle = ed.hitLoopHandle(contentX, 8.0f); handle >= 0)
    {
        drag = handle == 0 ? Drag::LoopStart : Drag::LoopEnd;
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    }
}

void PianoRollEditor::TimeRuler::mouseDoubleClick(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (!ed.hasClip || ed.recordingVisual)
        return;
    const float contentX = e.position.x + (float) ed.rollViewport.getViewPositionX();
    if (ed.hitLoopHandle(contentX, 8.0f) >= 0)
        return;
    const float xs = ed.contentXFromStep(ed.loopStartStep);
    const float xe = ed.contentXFromStep(ed.loopEndStep);
    if (contentX < xs || contentX > xe)
        return;
    ed.selectNotesInLoop();
}

void PianoRollEditor::TimeRuler::mouseDrag(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (drag == Drag::None) return;
    const float contentX = e.position.x + (float) ed.rollViewport.getViewPositionX();
    const double step = ed.stepFromContentX(contentX);
    if (drag == Drag::LoopStart)
        ed.setLoopSteps(step, ed.loopEndStep, true);
    else
        ed.setLoopSteps(ed.loopStartStep, step, true);
}

void PianoRollEditor::TimeRuler::mouseUp(const juce::MouseEvent&)
{
    auto& ed = owner;
    if (drag == Drag::None) return;
    const double div = (double) juce::jmax(1, ed.divisionSteps);
    auto snap = [div](double s) { return std::round(s / div) * div; };
    if (drag == Drag::LoopStart)
        ed.setLoopSteps(snap(ed.loopStartStep), ed.loopEndStep, true);
    else
        ed.setLoopSteps(ed.loopStartStep, snap(ed.loopEndStep), true);
    drag = Drag::None;
    setMouseCursor(juce::MouseCursor::NormalCursor);
}

// ── KeyGutter ────────────────────────────────────────────────────────────────

void PianoRollEditor::KeyGutter::paint(juce::Graphics& g)
{
    auto& ed = owner;
    // Dark well behind the keys (matches classic piano-roll chrome).
    g.setColour(ds::rollchrome());
    g.fillAll();

    const int viewY = ed.rollViewport.getViewPositionY();
    const float rowH = ed.effRowH();
    const float W = (float) getWidth() - 1.0f;
    const auto selCol = ed.selectionColour();

    std::set<int> selectedPitches;
    for (const auto& n : ed.grooved)
        if (ed.selection.count(n.id) > 0)
            selectedPitches.insert(n.pitch);

    const int firstRow = juce::jmax(0, (int) std::floor((float) viewY / rowH));
    const int lastRow = juce::jmin(ed.numRows() - 1,
                                   (int) std::ceil((float) (viewY + getHeight()) / rowH));

    // Pass 1 — flat white keys (reference: minimal, no loud bevels).
    for (int row = firstRow; row <= lastRow; ++row)
    {
        const int pitch = ed.pitchForRow(row);
        if (isBlackKeyPitch(pitch)) continue;

        const float y = (float) row * rowH - (float) viewY;
        auto key = juce::Rectangle<float>(0.0f, y, W, rowH);
        g.setColour(colours::kbWhite());
        g.fillRect(key);

        if (!ed.edit.isNoteFilterEnabled(pitch))
        {
            g.setColour(ds::trk().withAlpha(0.55f));
            g.fillRect(key);
        }
        if (selectedPitches.count(pitch) > 0)
        {
            g.setColour(selCol.withAlpha(0.35f));
            g.fillRect(key);
            g.setColour(selCol);
            g.fillRect(W - 2.0f, y, 2.0f, rowH);
        }

        g.setColour(contrastLineOn(colours::kbWhite()));
        g.fillRect(0.0f, y + rowH - 0.5f, W, 0.5f);
    }

    // Pass 2 — flat black keys (shorter).
    for (int row = firstRow; row <= lastRow; ++row)
    {
        const int pitch = ed.pitchForRow(row);
        if (!isBlackKeyPitch(pitch)) continue;

        const float y = (float) row * rowH - (float) viewY;
        const float keyW = W * 0.62f;
        auto key = juce::Rectangle<float>(0.0f, y + 0.5f, keyW, rowH - 1.0f);
        g.setColour(colours::kbBlack());
        g.fillRoundedRectangle(key, juce::jmin(2.0f, rowH * 0.25f));

        if (!ed.edit.isNoteFilterEnabled(pitch))
        {
            g.setColour(ds::tx3());
            g.fillRoundedRectangle(key, juce::jmin(2.0f, rowH * 0.25f));
        }

        if (selectedPitches.count(pitch) > 0)
        {
            g.setColour(selCol);
            g.drawRoundedRectangle(key.reduced(0.5f), juce::jmin(2.0f, rowH * 0.25f), 1.2f);
        }
    }

    // Pass 3 — key names (Settings → Note labels). Horizontal mono labels: white
    // keys right-aligned across the gutter; black keys sit on the black key itself
    // (in scale / fold view, where every row is named).
    if (tweaks().noteLabels.load() != 0)
    {
        for (int row = firstRow; row <= lastRow; ++row)
        {
            const int pitch = ed.pitchForRow(row);
            const bool isC = (pitch % 12 == 0);
            if (!(ed.rowsCollapsed() || isC) || rowH < 9.0f) continue;
            const bool black = isBlackKeyPitch(pitch);
            if (black && !ed.rowsCollapsed()) continue;

            const float y = (float) row * rowH - (float) viewY;
            const float fontPt = juce::jlimit(9.0f, 12.0f, rowH * 0.8f);
            g.setFont(monoFont(fontPt, true));
            if (black)
            {
                // Inside the black key (same bounds as pass 2), never over the white keys.
                const float keyW = W * 0.62f;
                g.setColour(contrastInkOn(colours::kbBlack()));
                g.drawText(pitchName(pitch),
                           juce::Rectangle<float>(0.0f, y + 0.5f, keyW - 4.0f, rowH - 1.0f).toNearestInt(),
                           juce::Justification::centredRight, false);
            }
            else
            {
                g.setColour(ds::ink());
                g.drawText(pitchName(pitch),
                           juce::Rectangle<float>(0.0f, y, W - 6.0f, rowH).toNearestInt(),
                           juce::Justification::centredRight, false);
            }
        }
    }

    g.setColour(colours::line());
    g.fillRect(getLocalBounds().removeFromRight(1));
}

void PianoRollEditor::KeyGutter::mouseDown(const juce::MouseEvent& e)
{
    auto& ed = owner;
    if (!ed.hasClip) return;
    const int row = (int) std::floor((e.position.y + (float) ed.rollViewport.getViewPositionY())
                                     / ed.effRowH());
    if (row < 0 || row >= ed.numRows()) return;
    ed.selectPitch(ed.pitchForRow(row), e.mods.isShiftDown());
}

// ── VelocityLane ─────────────────────────────────────────────────────────────

void PianoRollEditor::VelocityLane::paint(juce::Graphics& g)
{
    auto& ed = owner;
    g.fillAll(ds::surface100());
    g.setColour(ds::line());
    g.fillRect(getLocalBounds().removeFromTop(1));

    auto header = getLocalBounds().removeFromTop(headerH).reduced(8, 0);
    auto caret = header.removeFromLeft(12).toFloat().withSizeKeepingCentre(9.0f, 9.0f);
    fx::drawStrokedChevron(g, caret, ds::inkMuted(), ed.velocityOpen);
    header.removeFromLeft(4);
    g.setColour(contrastInkOn(ds::surface100()));
    g.setFont(uiFontFixed(11.0f, false));
    g.drawText("Velocity", header, juce::Justification::centredLeft);

    if (!ed.hasClip || !ed.velocityOpen) return;

    auto lane = getLocalBounds().withTrimmedTop(headerH);
    juce::Graphics::ScopedSaveState clipLane(g);
    g.reduceClipRegion(lane);
    const float pps = ed.pxPerStep();
    const float viewX = (float) ed.rollViewport.getViewPositionX();
    const float laneTop = (float) lane.getY();
    const float laneH = (float) juce::jmax(1, lane.getHeight());
    auto yForVel = [&](int vel)
    {
        const float t = (float) juce::jlimit(0, 127, vel) / 127.0f;
        return laneTop + (1.0f - t) * laneH;
    };

    g.setFont(monoFontFixed(10.0f));
    const int ticks[] = { 127, 96, 64, 32, 0 };
    for (int vel : ticks)
    {
        const float y = yForVel(vel);
        g.setColour(contrastLineOn(ds::surface100()).withAlpha(vel == 0 ? 0.0f : 1.0f));
        g.drawLine((float) gutterW, y, (float) getWidth(), y, 1.0f);
        auto label = juce::Rectangle<int>(0, (int) std::lround(y) - 6, gutterW - 6, 12)
                         .getIntersection(lane);
        if (label.getHeight() < 8) continue;
        g.setColour(contrastInkOn(ds::surface100()));
        g.drawText(juce::String(vel), label, juce::Justification::centredRight, false);
    }

    // Bar and beat lines continue through the lane so bars line up with notes.
    {
        const float stepPx = pps;
        const double outSpan = (double) juce::jmax(1, ed.resolved.bars)
                             * (double) kStepsPerBar
                             * juce::jmax(0.25, ed.timeStretch);
        const int last = (int) std::ceil(outSpan);
        const auto ink = contrastLineOn(colours::rollBg());
        for (int s = 0; s <= last; s += 4)
        {
            const float x = std::round((float) gutterW + (float) s * stepPx - viewX);
            if (x < (float) gutterW - 2.0f || x > (float) getWidth() + 2.0f) continue;
            const bool isBar = (s % kStepsPerBar) == 0;
            g.setColour(ink.withAlpha(isBar ? 0.95f : 0.55f));
            g.fillRect(x, laneTop, isBar ? 2.0f : 1.0f, laneH);
        }
    }

    // Bar graph: velocity stems matching the roll notes (selected notes use the selection colour).
    g.setFont(monoFontFixed(9.0f));
    for (const auto& n : ed.grooved)
    {
        const float noteW = juce::jmax(4.0f, (float) (n.len * ed.timeStretch) * pps);
        const float x = (float) gutterW + ed.contentXFromStep(n.start) - viewX;
        if (x + noteW < (float) gutterW - 4.0f || x > (float) getWidth() + 4.0f) continue;
        const int vel = ed.velocityForNote(n);
        const float top = yForVel(vel);
        const float bh = juce::jmax(2.0f, (float) lane.getBottom() - top);
        const bool sel = ed.selection.count(n.id) > 0;
        const float bw = juce::jlimit(3.0f, 7.0f, noteW - 2.0f);
        const float vn = (float) vel / 127.0f;
        const float a = juce::jmax(0.55f, 0.45f + 0.55f * vn);
        auto stemCol = sel ? ed.selectionColour() : ed.noteColour;
        if (!sel)
            stemCol = stemCol.interpolatedWith(ds::surface000(), (1.0f - vn) * 0.72f);
        const auto col = stemCol.withAlpha(a);
        {
            juce::Path path;
            const float rad = juce::jmin(3.0f, bw * 0.5f);
            auto bar = juce::Rectangle<float>(x + 0.5f, top, bw, bh + 3.0f);
            path.addRoundedRectangle(bar, rad);
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(path);
            g.setColour(col);
            g.fillRect(bar);
            g.setColour(col.brighter(0.25f).withAlpha(a * 0.4f));
            g.fillRect(bar.withTrimmedBottom(bar.getHeight() * 0.4f));
        }
        if (noteW >= 18.0f && top - laneTop >= 12.0f)
        {
            g.setColour(sel ? stemCol : colours::text2());
            g.drawText(juce::String(vel), juce::Rectangle<float>(x - 4.0f, top - 12.0f, 28.0f, 11.0f),
                       juce::Justification::centredLeft, false);
        }
    }

    if (ed.playing)
    {
        const float x = (float) gutterW + ed.contentXFromStep(ed.playheadStep) - viewX;
        g.setColour(ds::play());
        g.fillRect(x - 1.0f, laneTop, 2.0f, laneH);
    }
}

void PianoRollEditor::VelocityLane::mouseDown(const juce::MouseEvent& e)
{
    if (e.y <= headerH)
    {
        owner.velocityOpen = !owner.velocityOpen;
        owner.resized();
        if (owner.onVelocityFold)
            owner.onVelocityFold();
        return;
    }
    if (!owner.hasClip || !owner.velocityOpen) return;
    if (e.x < gutterW) return;
    if (const auto* n = owner.noteAtVelocityX(e.position.x))
    {
        dragNoteId = n->id;
        owner.setVelocityFromLaneY(dragNoteId, e.position.y);
    }
}

void PianoRollEditor::VelocityLane::mouseDrag(const juce::MouseEvent& e)
{
    if (dragNoteId >= 0)
        owner.setVelocityFromLaneY(dragNoteId, e.position.y);
}

void PianoRollEditor::VelocityLane::mouseUp(const juce::MouseEvent&)
{
    dragNoteId = -1;
}

// ── ScalePanel (Bottom placement) ────────────────────────────────────────────

int PianoRollEditor::ScalePanel::idealHeight() const
{
    return open ? headerH + bodyH : headerH;
}

void PianoRollEditor::ScalePanel::setOpen(bool shouldOpen)
{
    if (open == shouldOpen) return;
    open = shouldOpen;
    owner.resized();
}

bool PianoRollEditor::ScalePanel::hitTest(int x, int y)
{
    // Only the header captures clicks (fold toggle). The body lets sibling
    // scale controls (laid out on top) receive mouse input.
    juce::ignoreUnused(x);
    return y >= 0 && y < headerH;
}

void PianoRollEditor::ScalePanel::mouseDown(const juce::MouseEvent& e)
{
    if (e.y <= headerH)
        setOpen(!open);
}

void PianoRollEditor::ScalePanel::paint(juce::Graphics& g)
{
    g.fillAll(colours::panel());
    g.setColour(colours::line());
    g.fillRect(getLocalBounds().removeFromTop(1));

    auto header = getLocalBounds().removeFromTop(headerH).reduced(10, 0);
    auto caret = header.removeFromLeft(12).toFloat().withSizeKeepingCentre(10.0f, 10.0f);
    drawIcon(g, open ? icons::caretDown : icons::caretUp, caret, colours::text3(), 1.6f);
    header.removeFromLeft(6);
    g.setColour(colours::text2());
    g.setFont(uiFont(13.0f, true));
    g.drawText("SCALE", header, juce::Justification::centredLeft);
}

void PianoRollEditor::ScalePanel::resized()
{
    // Controls are siblings of this panel; PianoRollEditor::resized lays them out.
}

} // namespace pflow
