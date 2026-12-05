#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

GrainShaperProcessor::GrainShaperProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        lanePoints[(size_t) l] = gs::rhythm::flat (gs::rhythm::neutralY (l));
        laneGrid[(size_t) l].store (gs::rhythm::gridIndex ("1/16"));
        modulator.setTable (l, lanePoints[(size_t) l]);
        bakedKey[(size_t) l] = -1;
    }
    triggerOffsets.reserve (256);
    startTimerHz (15);
   #if JUCE_LINUX
    // Used only by the Linux screenshot check: preload a sample.
    if (auto path = SystemStats::getEnvironmentVariable ("GRAIN_SHAPER_PRELOAD", {}); path.isNotEmpty())
        for (auto& f : StringArray::fromTokens (path, ";", {}))   // several = load one after another (tests replacing)
            loadSampleFileAsync (File (f), nullptr);
   #endif
}

AudioProcessorValueTreeState::ParameterLayout GrainShaperProcessor::createLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto fmt = [] (std::function<String (float)> f)
    { return AudioParameterFloatAttributes().withStringFromValueFunction ([f] (float v, int) { return f (v); }); };
    auto pct = fmt ([] (float v) { return String (roundToInt (v * 100.0f)) + " %"; });
    auto skewed = [] (float lo, float hi, float centre) { NormalisableRange<float> r (lo, hi); r.setSkewForCentre (centre); return r; };
    auto secs = fmt ([] (float v) { return v < 1.0f ? String (roundToInt (v * 1000.0f)) + " ms" : String (v, 2) + " s"; });
    auto add = [&layout] (auto p) { layout.add (std::move (p)); };

    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::engineMode, 1 }, "Mode", gs::engineModeNames(), 0));
    add (std::make_unique<AudioParameterBool> (ParameterID { PID::loop, 1 }, "Loop", true));
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::scrubMode, 1 }, "Sampler Position Mode", gs::scrubModeNames(), 0));
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::quality, 1 }, "Quality", gs::qualityNames(), 1));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::declick, 1 }, "De-click", skewed (0.3f, 20.0f, 3.0f), 2.0f,
                                                fmt ([] (float v) { return String (v, v < 10 ? 1 : 0) + " ms"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::loopXfade, 1 }, "Loop Crossfade", skewed (1.0f, 100.0f, 15.0f), 10.0f,
                                                fmt ([] (float v) { return String (roundToInt (v)) + " ms"; })));
    add (std::make_unique<AudioParameterBool> (ParameterID { PID::zeroSnap, 1 }, "Zero Snap", false));
    add (std::make_unique<AudioParameterBool> (ParameterID { PID::originalPitch, 1 }, "Original Pitch", false));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::position, 1 }, "Position", NormalisableRange<float> (0, 1), 0.25f, pct));
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::scanMode, 1 }, "Scan", gs::scanModeNames(), 0));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::scanSpeed, 1 }, "Scan Speed", skewed (0.01f, 4.0f, 0.5f), 0.25f,
                                                fmt ([] (float v) { return String (v, 2) + "x"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::spray, 1 }, "Spray", NormalisableRange<float> (0, 1), 0.05f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::size, 1 }, "Grain Size", skewed (5.0f, 1000.0f, 120.0f), 120.0f,
                                                fmt ([] (float v) { return String (roundToInt (v)) + " ms"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::density, 1 }, "Density", skewed (1.0f, 200.0f, 25.0f), 20.0f,
                                                fmt ([] (float v) { return String (v, v < 10 ? 1 : 0) + " /s"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::pitch, 1 }, "Pitch", NormalisableRange<float> (-24, 24, 1), 0.0f,
                                                fmt ([] (float v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " st"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::fine, 1 }, "Fine", NormalisableRange<float> (-100, 100), 0.0f,
                                                fmt ([] (float v) { return String (roundToInt (v)) + " ct"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::pitchRandom, 1 }, "Random Pitch", NormalisableRange<float> (0, 12), 0.0f,
                                                fmt ([] (float v) { return String::fromUTF8 ("\xc2\xb1") + String (v, 1) + " st"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::detune, 1 }, "Detune", NormalisableRange<float> (0, 100), 0.0f,
                                                fmt ([] (float v) { return String (roundToInt (v)) + " ct"; })));
    add (std::make_unique<AudioParameterBool> (ParameterID { PID::keyTrack, 1 }, "Key Track", true));
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::window, 1 }, "Window", gs::windowNames(), 0));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::reverse, 1 }, "Reverse", NormalisableRange<float> (0, 1), 0.0f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::panSpread, 1 }, "Pan Spread", NormalisableRange<float> (0, 1), 0.3f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::width, 1 }, "Width", NormalisableRange<float> (0, 2), 1.0f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::regionStart, 1 }, "Region Start", NormalisableRange<float> (0, 1), 0.0f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::regionEnd, 1 }, "Region End", NormalisableRange<float> (0, 1), 1.0f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::attack, 1 }, "Attack", skewed (0.001f, 5.0f, 0.3f), 0.01f, secs));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::decay, 1 }, "Decay", skewed (0.001f, 5.0f, 0.4f), 0.3f, secs));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::sustain, 1 }, "Sustain", NormalisableRange<float> (0, 1), 1.0f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::release, 1 }, "Release", skewed (0.005f, 10.0f, 0.8f), 0.6f, secs));
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::filterType, 1 }, "Filter", gs::filterNames(), 0));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::cutoff, 1 }, "Cutoff", skewed (20.0f, 20000.0f, 1200.0f), 8000.0f,
                                                fmt ([] (float v) { return v < 1000 ? String (roundToInt (v)) + " Hz" : String (v / 1000.0f, 1) + " kHz"; })));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::resonance, 1 }, "Resonance", NormalisableRange<float> (0, 1), 0.2f, pct));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::volume, 1 }, "Volume", NormalisableRange<float> (-48, 6), -6.0f,
                                                fmt ([] (float v) { return String (v, 1) + " dB"; })));

    // ---- rhythm
    add (std::make_unique<AudioParameterChoice> (ParameterID { PID::rhythmMode, 1 }, "Rhythm Mode", StringArray { "Sync", "Retrigger" }, 0));
    add (std::make_unique<AudioParameterFloat> (ParameterID { PID::swing, 1 }, "Swing", NormalisableRange<float> (0, 0.6f), 0.0f, pct));
    add (std::make_unique<AudioParameterBool> (ParameterID { PID::pitchSnap, 1 }, "Pitch Snap", true));
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        const auto name = gs::rhythm::laneName (l);
        add (std::make_unique<AudioParameterBool> (ParameterID { PID::laneOn (l), 1 }, name + " Lane On", false));
        add (std::make_unique<AudioParameterChoice> (ParameterID { PID::laneRate (l), 1 }, name + " Rate", gs::rhythm::rateNames(),
                                                     gs::rhythm::rateIndex ("1 bar")));
        add (std::make_unique<AudioParameterFloat> (ParameterID { PID::laneDepth (l), 1 }, name + " Depth", gs::rhythm::depthRange (l),
                                                    gs::rhythm::defaultDepth (l),
                                                    fmt ([l] (float v) { return gs::rhythm::depthText (l, v); })));
        add (std::make_unique<AudioParameterBool> (ParameterID { PID::laneAutoSmooth (l), 1 }, name + " Smooth", false));
        add (std::make_unique<AudioParameterFloat> (ParameterID { PID::laneSmooth (l), 1 }, name + " Glide", skewed (0.0f, 250.0f, 30.0f), 0.0f,
                                                    fmt ([] (float v) { return String (roundToInt (v)) + " ms"; })));
        add (std::make_unique<AudioParameterFloat> (ParameterID { PID::laneHz (l), 1 }, name + " Free Rate", skewed (0.02f, 20.0f, 1.0f), 1.0f,
                                                    fmt ([] (float v) { return String (v, v < 1 ? 2 : 1) + " Hz"; })));
        add (std::make_unique<AudioParameterChoice> (ParameterID { PID::laneSlope (l), 1 }, name + " Slope", gs::rhythm::slopeNames(), 0));
        add (std::make_unique<AudioParameterFloat> (ParameterID { PID::laneSlopeAmt (l), 1 }, name + " Slope Amount", NormalisableRange<float> (0, 1), 0.5f, pct));
    }
    return layout;
}

bool GrainShaperProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == AudioChannelSet::stereo() || out == AudioChannelSet::mono();
}

void GrainShaperProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    modulator.prepare (sampleRate);
    if (std::abs (preparedRate.load() - sampleRate) > 0.01)
    {
        preparedRate.store (sampleRate);
        if (auto s = getSample())
        {
            auto converted = makeEngineSample (s, sampleRate);
            const SpinLock::ScopedLockType lock (sampleLock);
            pendingSample = converted;
            samplePending = true;
        }
    }
    keyboardState.reset();
}

gs::GrainParams GrainShaperProcessor::currentParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    gs::GrainParams p;
    p.mode        = (gs::EngineMode) (int) v (PID::engineMode);
    p.loop        = v (PID::loop) > 0.5f;
    p.scrub       = (gs::ScrubMode) (int) v (PID::scrubMode);
    p.quality     = (gs::Quality) (int) v (PID::quality);
    p.declickMs   = v (PID::declick);
    p.loopXfadeMs = v (PID::loopXfade);
    p.zeroSnap    = v (PID::zeroSnap) > 0.5f;
    p.originalPitch = v (PID::originalPitch) > 0.5f;
    p.position    = v (PID::position);
    p.scanMode    = (gs::ScanMode) (int) v (PID::scanMode);
    p.scanSpeed   = v (PID::scanSpeed);
    p.spray       = v (PID::spray);
    p.sizeMs      = v (PID::size);
    p.density     = v (PID::density);
    p.pitch       = v (PID::pitch);
    p.fine        = v (PID::fine);
    p.pitchRandom = v (PID::pitchRandom);
    p.detune      = v (PID::detune);
    p.keyTrack    = v (PID::keyTrack) > 0.5f;
    p.window      = (gs::WindowType) (int) v (PID::window);
    p.reverse     = v (PID::reverse);
    p.panSpread   = v (PID::panSpread);
    p.width       = v (PID::width);
    p.regionStart = v (PID::regionStart);
    p.regionEnd   = v (PID::regionEnd);
    p.attack      = v (PID::attack);
    p.decay       = v (PID::decay);
    p.sustain     = v (PID::sustain);
    p.release     = v (PID::release);
    p.filter      = (gs::FilterType) (int) v (PID::filterType);
    p.cutoff      = v (PID::cutoff);
    p.resonance   = v (PID::resonance);
    p.volumeDb    = v (PID::volume);
    return p;
}

void GrainShaperProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    buffer.clear();

    {
        const SpinLock::ScopedTryLockType lock (sampleLock);
        if (lock.isLocked() && samplePending)
        {
            engine.setSample (pendingSample);
            samplePending = false;
        }
    }

    const int numSamples = buffer.getNumSamples();
    keyboardState.processNextMidiBuffer (midi, 0, numSamples, true);

    const auto baseParams = currentParams();
    const double sr = getSampleRate() > 0 ? getSampleRate() : 44100.0;

    // ---- host tempo / position
    double tempo = 120.0, ppq = 0.0;
    bool playing = false, havePpq = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) tempo = jlimit (20.0, 999.0, *b);
            if (auto q = pos->getPpqPosition()) { ppq = *q; havePpq = true; }
            playing = pos->getIsPlaying();
        }
    bpm.store (tempo);
    hostPlaying.store (playing);
    const double beatsPerSample = tempo / (60.0 * sr);
    const bool retrigger = apvts.getRawParameterValue (PID::rhythmMode)->load() > 0.5f;
    const bool useHost = ! retrigger && playing && havePpq;

    // ---- lane settings for this block
    std::array<gs::rhythm::LaneRuntime, gs::rhythm::NumLanes> lanes;
    bool filterLaneOn = false;
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        auto& rt = lanes[(size_t) l];
        rt.on = apvts.getRawParameterValue (PID::laneOn (l))->load() > 0.5f;
        const int rate = (int) apvts.getRawParameterValue (PID::laneRate (l))->load();
        rt.cycleBeats = gs::rhythm::isFreeRate (rate)
                          ? (tempo / 60.0) / jmax (0.001, (double) apvts.getRawParameterValue (PID::laneHz (l))->load())
                          : gs::rhythm::rateBeats (rate);
        rt.gridSteps = gs::rhythm::gridSteps (rate, laneGrid[(size_t) l].load());
        rt.depth = apvts.getRawParameterValue (PID::laneDepth (l))->load();
        rt.smoothMs = apvts.getRawParameterValue (PID::laneSmooth (l))->load();
        rt.autoSmooth = apvts.getRawParameterValue (PID::laneAutoSmooth (l))->load() > 0.5f;
        if (l == gs::rhythm::Filter && rt.on && rt.depth > 0.0f) filterLaneOn = true;
    }
    const float swing = apvts.getRawParameterValue (PID::swing)->load();
    const bool snap = apvts.getRawParameterValue (PID::pitchSnap)->load() > 0.5f;

    auto params = baseParams;
    if (filterLaneOn && params.filter == gs::FilterType::Off)
        params.filter = gs::FilterType::LowPass; // a filter lane needs a filter to move

    auto beatAt = [&] (int offset) { return useHost ? ppq + offset * beatsPerSample
                                                    : internalBeat + offset * beatsPerSample; };

    // Render in short slices so the drawn rhythm is followed closely, splitting at MIDI events.
    constexpr int kSlice = 32;
    auto renderRange = [&] (int from, int to)
    {
        for (int p = from; p < to; p += kSlice)
        {
            const int n = jmin (kSlice, to - p);
            const auto mod = modulator.compute (beatAt (p), lanes, swing, snap, n);
            triggerOffsets.clear();
            modulator.collectTriggers (beatAt (p), beatsPerSample, n, lanes[gs::rhythm::Trigger], swing, triggerOffsets);
            engine.render (buffer, p, n, params, mod, &triggerOffsets);
        }
    };

    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = jlimit (0, numSamples, meta.samplePosition);
        if (at > pos) { renderRange (pos, at); pos = at; }
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            // a new phrase restarts the rhythm (always in Retrigger mode, and in Sync mode while the host is stopped)
            if (heldNotes == 0 && ! useHost)
            {
                internalBeat = -at * beatsPerSample;
                modulator.reset();
            }
            ++heldNotes;
            modulator.restartTriggers(); // a new note fires on its current trigger step right away
            engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        }
        else if (m.isNoteOff())
        {
            heldNotes = jmax (0, heldNotes - 1);
            engine.noteOff (m.getNoteNumber());
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            heldNotes = 0;
            engine.allNotesOff();
        }
    }
    if (pos < numSamples)
        renderRange (pos, numSamples);

    internalBeat += numSamples * beatsPerSample;
    if (internalBeat > 1.0e6) internalBeat = std::fmod (internalBeat, 32.0);
}

//==============================================================================
gs::SamplePtr GrainShaperProcessor::makeEngineSample (const gs::SamplePtr& s, double rate)
{
    if (s == nullptr || rate <= 0.0 || std::abs (s->sampleRate - rate) < 0.01)
        return s;
    auto c = std::make_shared<gs::SampleData>();
    c->audio = gs::resampleBuffer (s->audio, s->sampleRate, rate);
    c->sampleRate = rate;
    c->name = s->name;
    c->sourceFile = s->sourceFile;
    return c;
}

void GrainShaperProcessor::setSampleInternal (gs::SamplePtr s)
{
    auto converted = makeEngineSample (s, preparedRate.load());
    {
        const SpinLock::ScopedLockType lock (sampleLock);
        pendingSample = converted;
        samplePending = true;
        uiSample = s;
    }
    sendChangeMessage();
}

GrainShaperProcessor::~GrainShaperProcessor()
{
    loadGeneration.store (-1);
    loader.removeAllJobs (true, 10000);
}

void GrainShaperProcessor::loadSampleFileAsync (const File& file, std::function<void (Result)> done)
{
    const int gen = ++loadGeneration;
    loader.addJob ([this, file, gen, done]
    {
        gs::SamplePtr s;
        auto r = gs::loadSample (file, s);
        if (loadGeneration.load() != gen) return;          // a newer drop replaced this one
        if (r.wasOk()) setSampleInternal (s);               // thread-safe hand-off (also converts the rate)
        if (done) MessageManager::callAsync ([done, r] { done (r); });
    });
}

Result GrainShaperProcessor::loadSampleFile (const File& file)
{
    gs::SamplePtr s;
    auto r = gs::loadSample (file, s);
    if (r.wasOk())
        setSampleInternal (s);
    return r;
}

gs::SamplePtr GrainShaperProcessor::getSample() const
{
    const SpinLock::ScopedLockType lock (sampleLock);
    return uiSample;
}

void GrainShaperProcessor::getStateInformation (MemoryBlock& dest)
{
    if (auto xml = createStateXml())
        copyXmlToBinary (*xml, dest);
}

std::unique_ptr<XmlElement> GrainShaperProcessor::createStateXml()
{
    auto state = apvts.copyState();
    state.setProperty ("presetName", presetName, nullptr);
    ValueTree sampleTree ("SAMPLE");
    if (auto s = getSample())
    {
        sampleTree.setProperty ("name", s->name, nullptr);
        sampleTree.setProperty ("path", s->sourceFile.getFullPathName(), nullptr);
        sampleTree.setProperty ("flac", gs::encodeSample (*s).toBase64Encoding(), nullptr);
    }
    state.appendChild (sampleTree, nullptr);
    {
        auto rhythmTree = gs::rhythm::patternToTree (currentPattern());
        rhythmTree.removeProperty ("swing", nullptr); // swing, rates, depths etc. live in the parameters
        state.appendChild (rhythmTree, nullptr);
    }
    return state.createXml();
}

void GrainShaperProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        applyStateXml (*xml);
}

bool GrainShaperProcessor::applyStateXml (const XmlElement& xml)
{
    auto state = ValueTree::fromXml (xml);
    if (! state.hasType (apvts.state.getType())) return false;
    presetName = state.getProperty ("presetName", presetName).toString();

    auto sampleTree = state.getChildWithName ("SAMPLE");
    state.removeChild (sampleTree, nullptr);
    auto rhythmTree = state.getChildWithName ("RHYTHM");
    state.removeChild (rhythmTree, nullptr);
    apvts.replaceState (state);

    if (rhythmTree.isValid())
    {
        const auto pat = gs::rhythm::patternFromTree (rhythmTree);
        for (int l = 0; l < gs::rhythm::NumLanes; ++l)
        {
            setLanePoints (l, pat.lanes[(size_t) l].points, false);
            laneGrid[(size_t) l].store (pat.lanes[(size_t) l].grid);
        }
    }

    if (sampleTree.isValid() && sampleTree.hasProperty ("flac"))
    {
        MemoryBlock flac;
        flac.fromBase64Encoding (sampleTree.getProperty ("flac").toString());
        gs::SamplePtr s;
        const auto path = sampleTree.getProperty ("path").toString();
        if (gs::decodeSample (flac, sampleTree.getProperty ("name").toString(),
                              File::isAbsolutePath (path) ? File (path) : File(), s).wasOk())
            setSampleInternal (s);
    }
    sendChangeMessage();
    return true;
}

//==============================================================================
File GrainShaperProcessor::userPresetFolder()
{
    return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Grain Shaper").getChildFile ("Presets");
}

Result GrainShaperProcessor::savePresetFile (const File& file, const String& name)
{
    presetName = name;
    auto xml = createStateXml();
    if (xml == nullptr) return Result::fail ("Could not create the preset");
    file.getParentDirectory().createDirectory();
    MemoryOutputStream text;
    xml->writeTo (text);
    FileOutputStream out (file);
    if (! out.openedOk()) return Result::fail ("Could not write " + file.getFullPathName());
    out.setPosition (0);
    out.truncate();
    {
        GZIPCompressorOutputStream gz (out, 6);
        gz.write (text.getData(), text.getDataSize());
    }
    sendChangeMessage();
    return Result::ok();
}

Result GrainShaperProcessor::loadPresetFile (const File& file)
{
    MemoryBlock raw;
    if (! file.loadFileAsData (raw)) return Result::fail ("Could not read " + file.getFileName());
    String text;
    {
        MemoryInputStream in (raw, false);
        GZIPDecompressorInputStream gz (in);
        text = gz.readEntireStreamAsString();
    }
    if (! text.trimStart().startsWith ("<")) text = raw.toString(); // also accept plain XML
    auto xml = parseXML (text);
    if (xml == nullptr || ! applyStateXml (*xml))
        return Result::fail (file.getFileName() + " is not a Grain Shaper preset");
    presetName = file.getFileNameWithoutExtension();
    sendChangeMessage();
    return Result::ok();
}

void GrainShaperProcessor::resetToInit (bool clearSample)
{
    for (auto* param : getParameters())
        if (auto* rp = dynamic_cast<RangedAudioParameter*> (param))
        {
            rp->beginChangeGesture();
            rp->setValueNotifyingHost (rp->getDefaultValue());
            rp->endChangeGesture();
        }
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        setLanePoints (l, gs::rhythm::flat (gs::rhythm::neutralY (l)), false);
        setLaneGrid (l, gs::rhythm::gridIndex ("1/16"));
    }
    if (clearSample)
        setSampleInternal (nullptr);
    presetName = "Init";
    sendChangeMessage();
}

void GrainShaperProcessor::applySoundDesign (const gs::rhythm::PresetDef& d)
{
    for (auto& [id, value] : d.sound)
        setParam (id, value);
    applyPattern (d.pattern);
    presetName = d.name;
    sendChangeMessage();
}

//==============================================================================
gs::rhythm::Points GrainShaperProcessor::getLanePoints (int lane) const
{
    const ScopedLock sl (laneLock);
    return lanePoints[(size_t) jlimit (0, gs::rhythm::NumLanes - 1, lane)];
}

void GrainShaperProcessor::setLanePoints (int lane, const gs::rhythm::Points& pts, bool switchOn)
{
    if (! isPositiveAndBelow (lane, (int) gs::rhythm::NumLanes)) return;
    auto copy = pts;
    gs::rhythm::normalise (copy);
    {
        const ScopedLock sl (laneLock);
        lanePoints[(size_t) lane] = copy;
    }
    rebake (lane);
    if (switchOn && apvts.getRawParameterValue (PID::laneOn (lane))->load() < 0.5f)
        setParam (PID::laneOn (lane), 1.0f);
}

int GrainShaperProcessor::laneSteps (int lane) const
{
    const int rate = (int) apvts.getRawParameterValue (PID::laneRate (lane))->load();
    return gs::rhythm::gridSteps (rate, getLaneGrid (lane));
}

gs::rhythm::Points GrainShaperProcessor::getEffectivePoints (int lane) const
{
    const int mode = (int) apvts.getRawParameterValue (PID::laneSlope (lane))->load();
    const float amt = apvts.getRawParameterValue (PID::laneSlopeAmt (lane))->load();
    return gs::rhythm::applySlope (getLanePoints (lane), laneSteps (lane), mode, amt);
}

void GrainShaperProcessor::rebake (int lane)
{
    modulator.setTable (lane, lane == gs::rhythm::Trigger ? getLanePoints (lane) : getEffectivePoints (lane));
}

void GrainShaperProcessor::timerCallback()
{
    // Slope depends on parameters that can be automated: re-bake a lane's table when they change.
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        const int mode = (int) apvts.getRawParameterValue (PID::laneSlope (l))->load();
        const int amt = roundToInt (apvts.getRawParameterValue (PID::laneSlopeAmt (l))->load() * 1000.0f);
        const juce::int64 key = ((juce::int64) laneSteps (l) << 20) | ((juce::int64) mode << 12) | (juce::int64) amt;
        if (key != bakedKey[(size_t) l])
        {
            bakedKey[(size_t) l] = key;
            rebake (l);
        }
    }
}

int GrainShaperProcessor::getLaneGrid (int lane) const { return laneGrid[(size_t) jlimit (0, gs::rhythm::NumLanes - 1, lane)].load(); }
void GrainShaperProcessor::setLaneGrid (int lane, int g)
{
    if (isPositiveAndBelow (lane, (int) gs::rhythm::NumLanes)) { laneGrid[(size_t) lane].store (g); rebake (lane); }
}

void GrainShaperProcessor::setParam (const String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

gs::rhythm::Pattern GrainShaperProcessor::currentPattern() const
{
    gs::rhythm::Pattern p;
    p.swing = apvts.getRawParameterValue (PID::swing)->load();
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        auto& s = p.lanes[(size_t) l];
        s.on = apvts.getRawParameterValue (PID::laneOn (l))->load() > 0.5f;
        s.rate = (int) apvts.getRawParameterValue (PID::laneRate (l))->load();
        s.grid = getLaneGrid (l);
        s.depth = apvts.getRawParameterValue (PID::laneDepth (l))->load();
        s.smooth = apvts.getRawParameterValue (PID::laneSmooth (l))->load();
        s.autoSmooth = apvts.getRawParameterValue (PID::laneAutoSmooth (l))->load() > 0.5f;
        s.hz = apvts.getRawParameterValue (PID::laneHz (l))->load();
        s.slope = (int) apvts.getRawParameterValue (PID::laneSlope (l))->load();
        s.slopeAmount = apvts.getRawParameterValue (PID::laneSlopeAmt (l))->load();
        s.points = getLanePoints (l);
    }
    return p;
}

void GrainShaperProcessor::applyPattern (const gs::rhythm::Pattern& p)
{
    setParam (PID::swing, p.swing);
    for (int l = 0; l < gs::rhythm::NumLanes; ++l)
    {
        const auto& s = p.lanes[(size_t) l];
        setLanePoints (l, s.points, false);
        setLaneGrid (l, s.grid);
        setParam (PID::laneRate (l), (float) s.rate);
        setParam (PID::laneDepth (l), s.depth);
        setParam (PID::laneSmooth (l), s.smooth);
        setParam (PID::laneAutoSmooth (l), s.autoSmooth ? 1.0f : 0.0f);
        setParam (PID::laneHz (l), s.hz);
        setParam (PID::laneSlope (l), (float) s.slope);
        setParam (PID::laneSlopeAmt (l), s.slopeAmount);
        setParam (PID::laneOn (l), s.on ? 1.0f : 0.0f);
    }
    sendChangeMessage();
}

File GrainShaperProcessor::userRhythmFolder()
{
    return File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Grain Shaper").getChildFile ("Rhythms");
}

AudioProcessorEditor* GrainShaperProcessor::createEditor() { return new GrainShaperEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrainShaperProcessor(); }
