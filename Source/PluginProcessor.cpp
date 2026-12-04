#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

GrainShaperProcessor::GrainShaperProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
   #if JUCE_LINUX
    // Used only by the Linux screenshot check: preload a sample.
    if (auto path = SystemStats::getEnvironmentVariable ("GRAIN_SHAPER_PRELOAD", {}); path.isNotEmpty())
        loadSampleFile (File (path));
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
    keyboardState.reset();
}

gs::GrainParams GrainShaperProcessor::currentParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    gs::GrainParams p;
    p.position    = v (PID::position);
    p.scanMode    = (gs::ScanMode) (int) v (PID::scanMode);
    p.scanSpeed   = v (PID::scanSpeed);
    p.spray       = v (PID::spray);
    p.sizeMs      = v (PID::size);
    p.density     = v (PID::density);
    p.pitch       = v (PID::pitch);
    p.fine        = v (PID::fine);
    p.pitchRandom = v (PID::pitchRandom);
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

    const auto params = currentParams();
    const gs::Modulation mod; // rhythm lanes arrive in checkpoint 2

    // Render between MIDI events so notes start sample-accurately.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = jlimit (0, numSamples, meta.samplePosition);
        if (at > pos)
        {
            engine.render (buffer, pos, at - pos, params, mod);
            pos = at;
        }
        const auto m = meta.getMessage();
        if (m.isNoteOn())                               engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
        else if (m.isNoteOff())                         engine.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
    }
    if (pos < numSamples)
        engine.render (buffer, pos, numSamples - pos, params, mod);
}

//==============================================================================
void GrainShaperProcessor::setSampleInternal (gs::SamplePtr s)
{
    {
        const SpinLock::ScopedLockType lock (sampleLock);
        pendingSample = s;
        samplePending = true;
        uiSample = s;
    }
    sendChangeMessage();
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
    auto state = apvts.copyState();
    ValueTree sampleTree ("SAMPLE");
    if (auto s = getSample())
    {
        sampleTree.setProperty ("name", s->name, nullptr);
        sampleTree.setProperty ("path", s->sourceFile.getFullPathName(), nullptr);
        sampleTree.setProperty ("flac", gs::encodeSample (*s).toBase64Encoding(), nullptr);
    }
    state.appendChild (sampleTree, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void GrainShaperProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto state = ValueTree::fromXml (*xml);
    if (! state.hasType (apvts.state.getType())) return;

    auto sampleTree = state.getChildWithName ("SAMPLE");
    state.removeChild (sampleTree, nullptr);
    apvts.replaceState (state);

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
}

AudioProcessorEditor* GrainShaperProcessor::createEditor() { return new GrainShaperEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GrainShaperProcessor(); }
