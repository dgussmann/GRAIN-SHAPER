#include "Rhythm.h"

namespace gs::rhythm
{
    using namespace juce;

    String laneName (int l)
    {
        static const char* n[] = { "Volume", "Position", "Pitch", "Filter", "Pan", "Density", "Trigger" };
        return n[jlimit (0, NumLanes - 1, l)];
    }
    String laneId (int l)
    {
        static const char* n[] = { "vol", "pos", "pitch", "filt", "pan", "dens", "trig" };
        return n[jlimit (0, NumLanes - 1, l)];
    }
    bool isBipolar (int l) { return l == Position || l == Pitch || l == Pan || l == Density; }
    float neutralY (int l) { return isBipolar (l) ? 0.5f : 1.0f; }

    //==============================================================================
    float bend (float t, float c)
    {
        if (std::abs (c) < 0.001f) return t;
        const float k = c * 7.0f;
        return (std::exp (k * t) - 1.0f) / (std::exp (k) - 1.0f);
    }

    float evaluate (const Points& pts, float x)
    {
        if (pts.empty()) return 0.5f;
        auto it = std::upper_bound (pts.begin(), pts.end(), x, [] (float v, const Point& p) { return v < p.x; });
        if (it == pts.begin()) return pts.front().y;
        if (it == pts.end())   return pts.back().y;
        const auto& b = *it;
        const auto& a = *(it - 1);
        const float w = b.x - a.x;
        if (w <= 0.0f) return b.y;
        return a.y + (b.y - a.y) * bend ((x - a.x) / w, a.curve);
    }

    void normalise (Points& pts)
    {
        for (auto& p : pts)
        {
            p.x = jlimit (0.0f, 1.0f, p.x);
            p.y = jlimit (0.0f, 1.0f, p.y);
            p.curve = jlimit (-1.0f, 1.0f, p.curve);
        }
        std::stable_sort (pts.begin(), pts.end(), [] (const Point& a, const Point& b) { return a.x < b.x; });
        if (pts.empty()) { pts = { { 0, 0.5f, 0 }, { 1, 0.5f, 0 } }; return; }
        if (pts.front().x > 0.0f) pts.insert (pts.begin(), { 0.0f, pts.front().y, 0.0f });
        if (pts.back().x < 1.0f)  pts.push_back ({ 1.0f, pts.back().y, 0.0f });

        auto same = [] (float a, float b) { return std::abs (a - b) < 1.0e-5f; };
        Points out;
        out.reserve (pts.size());
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const auto& p = pts[i];
            // exact duplicate of the previous point
            if (! out.empty() && same (out.back().x, p.x) && same (out.back().y, p.y)) continue;
            // three or more points at one x: keep only the first and the last
            if (out.size() >= 2 && same (out[out.size() - 1].x, p.x) && same (out[out.size() - 2].x, p.x))
            { out.back() = p; continue; }
            out.push_back (p);
        }
        // drop middle points of flat runs
        Points flatClean;
        for (size_t i = 0; i < out.size(); ++i)
        {
            if (i > 0 && i + 1 < out.size() && ! flatClean.empty()
                && same (flatClean.back().y, out[i].y) && same (out[i + 1].y, out[i].y)
                && ! same (flatClean.back().x, out[i].x) && ! same (out[i + 1].x, out[i].x))
                continue;
            flatClean.push_back (out[i]);
        }
        if (flatClean.size() < 2) flatClean.push_back ({ 1.0f, flatClean.back().y, 0.0f });
        flatClean.front().x = 0.0f;
        flatClean.back().x = 1.0f;
        pts = std::move (flatClean);
    }

    String toString (const Points& pts)
    {
        StringArray parts;
        for (auto& p : pts)
            parts.add (String (p.x, 5) + "," + String (p.y, 5) + "," + String (p.curve, 3));
        return parts.joinIntoString (";");
    }

    Points fromString (const String& s)
    {
        Points pts;
        for (auto& part : StringArray::fromTokens (s, ";", {}))
        {
            auto v = StringArray::fromTokens (part, ",", {});
            if (v.size() >= 2)
                pts.push_back ({ v[0].getFloatValue(), v[1].getFloatValue(), v.size() > 2 ? v[2].getFloatValue() : 0.0f });
        }
        normalise (pts);
        return pts;
    }

    Points flat (float y) { return { { 0, y, 0 }, { 1, y, 0 } }; }

    void paintBlock (Points& pts, float x0, float x1, float y)
    {
        x0 = jlimit (0.0f, 1.0f, x0); x1 = jlimit (0.0f, 1.0f, x1);
        if (x1 <= x0) return;
        const float leftY  = evaluate (pts, std::max (0.0f, x0 - 1.0e-6f));
        const float rightY = evaluate (pts, x1);
        Points out;
        for (auto& p : pts) if (p.x < x0) out.push_back (p);
        if (x0 > 0.0f) out.push_back ({ x0, leftY, 0 });
        out.push_back ({ x0, y, 0 });
        out.push_back ({ x1, y, 0 });
        if (x1 < 1.0f) out.push_back ({ x1, rightY, 0 });
        for (auto& p : pts) if (p.x > x1) out.push_back (p);
        // the segment leading into x0 keeps its own curve; it must not inherit across the jump
        pts = std::move (out);
        normalise (pts);
    }

    Points inverted (const Points& in)
    {
        auto p = in;
        for (auto& pt : p) { pt.y = 1.0f - pt.y; pt.curve = -pt.curve; }
        return p;
    }

    Points reversed (const Points& in)
    {
        Points p;
        for (int i = (int) in.size() - 1; i >= 0; --i)
        {
            Point pt = in[(size_t) i];
            pt.x = 1.0f - pt.x;
            // the segment that now starts here used to end here: mirror its bend
            pt.curve = i > 0 ? -in[(size_t) i - 1].curve : 0.0f;
            p.push_back (pt);
        }
        normalise (p);
        return p;
    }

    Points shifted (const Points& in, float dx)
    {
        dx -= std::floor (dx);
        if (dx < 1.0e-6f || dx > 1.0f - 1.0e-6f) return in;
        const float cut = 1.0f - dx;
        const float leftY = evaluate (in, std::max (0.0f, cut - 1.0e-6f));
        const float rightY = evaluate (in, cut);
        float cutCurve = 0.0f;
        for (auto& pt : in) if (pt.x <= cut) cutCurve = pt.curve;
        Points out;
        out.push_back ({ 0.0f, rightY, cutCurve });
        for (auto& pt : in) if (pt.x > cut && pt.x < 1.0f) out.push_back ({ pt.x - cut, pt.y, pt.curve });
        out.push_back ({ dx, in.back().y, 0.0f });
        for (auto& pt : in) if (pt.x <= cut) out.push_back ({ pt.x + dx, pt.y, pt.curve });
        out.push_back ({ 1.0f, leftY, 0.0f });
        normalise (out);
        return out;
    }

    std::vector<float> euclid (int hits, int n, int rotate)
    {
        std::vector<float> v ((size_t) jmax (1, n), 0.0f);
        hits = jlimit (0, n, hits);
        for (int i = 0; i < hits; ++i)
            v[(size_t) ((i * n / jmax (1, hits) + rotate) % n)] = 1.0f;
        return v;
    }

    StringArray slopeNames() { return { "Off", "Rising", "Falling", "All" }; }

    Points applySlope (const Points& in, int steps, int mode, float amount)
    {
        if (mode == SlopeOff || amount <= 0.0f || in.size() < 3) return in;
        const float w = jlimit (0.0f, 1.0f, amount) / (float) jmax (1, steps);
        Points p = in;
        for (size_t i = 0; i + 1 < p.size(); ++i)
        {
            if (std::abs (p[i + 1].x - p[i].x) > 1.0e-6f) continue;        // not a jump
            const bool rising = p[i + 1].y > p[i].y;
            const bool use = mode == SlopeAll || (mode == SlopeRising && rising) || (mode == SlopeFalling && ! rising);
            if (! use) continue;
            const float limit = i + 2 < p.size() ? p[i + 2].x : 1.0f;
            const float target = std::min (p[i + 1].x + w, limit);
            // ramp from the old level to the new one: the jump's second point moves right,
            // and the level it reached holds from there.
            const float newY = p[i + 1].y;
            p[i + 1].x = target;
            juce::ignoreUnused (newY);
        }
        normalise (p);
        return p;
    }

    //==============================================================================
    namespace
    {
        struct Rate { const char* name; double beats; };
        const Rate rates[] = {
            { "8 bars", 32 }, { "4 bars", 16 }, { "2 bars", 8 }, { "1 bar", 4 },
            { "1/2 D", 3 }, { "1/2", 2 }, { "1/2 T", 4.0 / 3.0 },
            { "1/4 D", 1.5 }, { "1/4", 1 }, { "1/4 T", 2.0 / 3.0 },
            { "1/8 D", 0.75 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 },
            { "1/16 D", 0.375 }, { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 },
            { "1/32", 0.125 }, { "1/32 T", 1.0 / 12.0 }, { "Free (Hz)", 4.0 } };
        const Rate grids[] = {
            { "1/2", 2 }, { "1/4", 1 }, { "1/4 T", 2.0 / 3.0 }, { "1/8", 0.5 }, { "1/8 T", 1.0 / 3.0 },
            { "1/16", 0.25 }, { "1/16 T", 1.0 / 6.0 }, { "1/32", 0.125 }, { "1/32 T", 1.0 / 12.0 }, { "1/64", 1.0 / 16.0 } };
    }

    StringArray rateNames() { StringArray a; for (auto& r : rates) a.add (r.name); return a; }
    bool isFreeRate (int i) { return i == (int) std::size (rates) - 1; }
    double rateBeats (int i) { return rates[jlimit (0, (int) std::size (rates) - 1, i)].beats; }
    int rateIndex (const String& n) { return jmax (0, rateNames().indexOf (n)); }
    StringArray gridNames() { StringArray a; for (auto& r : grids) a.add (r.name); return a; }
    double gridBeats (int i) { return grids[jlimit (0, (int) std::size (grids) - 1, i)].beats; }
    int gridIndex (const String& n) { return jmax (0, gridNames().indexOf (n)); }
    int gridSteps (int rateIdx, int gridIdx)
    {
        return jlimit (1, 128, (int) std::round (rateBeats (rateIdx) / gridBeats (gridIdx)));
    }

    float applySwing (float phase, int nSteps, float swing)
    {
        if (swing <= 0.0f || nSteps < 2) return phase;
        const float pos = phase * (float) nSteps;
        const float pair = std::floor (pos * 0.5f);
        if (pair * 2.0f + 2.0f > (float) nSteps) return phase; // odd step at the end: no partner
        const float u = pos - pair * 2.0f;
        const float s = jlimit (0.0f, 0.9f, swing);
        const float warped = u < 1.0f + s ? u / (1.0f + s) : 1.0f + (u - (1.0f + s)) / (1.0f - s);
        return (pair * 2.0f + warped) / (float) nSteps;
    }

    //==============================================================================
    NormalisableRange<float> depthRange (int l)
    {
        switch (l)
        {
            case Pitch:   return { 0.0f, 24.0f, 1.0f };
            case Filter:  return { 0.0f, 8.0f };
            case Density: return { 0.0f, 4.0f };
            case Trigger: return { 1.0f, 8.0f, 1.0f };
            default:      return { 0.0f, 1.0f };
        }
    }

    float defaultDepth (int l)
    {
        switch (l)
        {
            case Pitch:   return 12.0f;
            case Filter:  return 5.0f;
            case Density: return 2.0f;
            case Trigger: return 1.0f;
            default:      return 1.0f;
        }
    }

    String depthText (int l, float d)
    {
        switch (l)
        {
            case Pitch:   return String::fromUTF8 ("\xc2\xb1") + String (roundToInt (d)) + " st";
            case Filter:  return String (d, 1) + " oct";
            case Density: return String::fromUTF8 ("\xc2\xb1") + String (d, 1) + " oct";
            case Trigger: return roundToInt (d) <= 1 ? String ("1 grain / hit") : String (roundToInt (d)) + " grains / hit";
            case Position:return String::fromUTF8 ("\xc2\xb1") + String (roundToInt (d * 50.0f)) + " %";
            default:      return String (roundToInt (d * 100.0f)) + " %";
        }
    }

    //==============================================================================
    Pattern::Pattern()
    {
        for (int l = 0; l < NumLanes; ++l)
        {
            lanes[(size_t) l].points = flat (neutralY (l));
            lanes[(size_t) l].depth = defaultDepth (l);
        }
    }

    ValueTree patternToTree (const Pattern& p)
    {
        ValueTree t ("RHYTHM");
        t.setProperty ("swing", p.swing, nullptr);
        for (int l = 0; l < NumLanes; ++l)
        {
            const auto& s = p.lanes[(size_t) l];
            ValueTree lane ("LANE");
            lane.setProperty ("id", laneId (l), nullptr);
            lane.setProperty ("on", s.on, nullptr);
            lane.setProperty ("rate", rateNames()[s.rate], nullptr);
            lane.setProperty ("grid", gridNames()[s.grid], nullptr);
            lane.setProperty ("depth", s.depth, nullptr);
            lane.setProperty ("smooth", s.smooth, nullptr);
            lane.setProperty ("autoSmooth", s.autoSmooth, nullptr);
            lane.setProperty ("hz", s.hz, nullptr);
            lane.setProperty ("slope", slopeNames()[s.slope], nullptr);
            lane.setProperty ("slopeAmount", s.slopeAmount, nullptr);
            lane.setProperty ("points", toString (s.points), nullptr);
            t.appendChild (lane, nullptr);
        }
        return t;
    }

    Pattern patternFromTree (const ValueTree& t)
    {
        Pattern p;
        p.swing = (float) t.getProperty ("swing", 0.0f);
        for (auto lane : t)
        {
            int l = -1;
            for (int i = 0; i < NumLanes; ++i) if (lane.getProperty ("id").toString() == laneId (i)) l = i;
            if (l < 0) continue;
            auto& s = p.lanes[(size_t) l];
            s.on = (bool) lane.getProperty ("on", false);
            s.rate = rateIndex (lane.getProperty ("rate", "1 bar").toString());
            s.grid = gridIndex (lane.getProperty ("grid", "1/16").toString());
            s.depth = (float) lane.getProperty ("depth", defaultDepth (l));
            s.smooth = (float) lane.getProperty ("smooth", 0.0f);
            s.autoSmooth = (bool) lane.getProperty ("autoSmooth", false);
            s.hz = (float) lane.getProperty ("hz", 1.0f);
            s.slope = jmax (0, slopeNames().indexOf (lane.getProperty ("slope", "Off").toString()));
            s.slopeAmount = (float) lane.getProperty ("slopeAmount", 0.5f);
            if (lane.hasProperty ("points")) s.points = fromString (lane.getProperty ("points").toString());
        }
        return p;
    }

    //==============================================================================
    Points steps (const std::vector<float>& levels, float slide)
    {
        Points pts;
        const int n = (int) levels.size();
        if (n == 0) return flat (0.5f);
        slide = jlimit (0.0f, 1.0f, slide);
        for (int i = 0; i < n; ++i)
        {
            const float x0 = (float) i / (float) n, x1 = (float) (i + 1) / (float) n;
            pts.push_back ({ x0, levels[(size_t) i], 0 });
            if (slide < 1.0f)
                pts.push_back ({ x1 - slide * (x1 - x0), levels[(size_t) i], 0 });
        }
        pts.push_back ({ 1.0f, slide > 0.0f ? levels[0] : levels.back(), 0 });
        normalise (pts);
        return pts;
    }

    Points gate (const std::vector<float>& levels, float duty)
    {
        Points pts;
        const int n = (int) levels.size();
        if (n == 0) return flat (1.0f);
        duty = jlimit (0.05f, 1.0f, duty);
        for (int i = 0; i < n; ++i)
        {
            const float x0 = (float) i / (float) n, w = 1.0f / (float) n;
            const float lv = levels[(size_t) i];
            pts.push_back ({ x0, lv, 0 });
            if (duty < 1.0f)
            {
                pts.push_back ({ x0 + duty * w, lv, 0 });
                pts.push_back ({ x0 + duty * w, 0.0f, 0 });
                pts.push_back ({ x0 + w, 0.0f, 0 });
            }
            else
                pts.push_back ({ x0 + w, lv, 0 });
        }
        normalise (pts);
        return pts;
    }

    Points semitoneSteps (const std::vector<int>& semis, float depth, float slide)
    {
        std::vector<float> lv;
        for (int s : semis) lv.push_back (jlimit (0.0f, 1.0f, 0.5f + (float) s / (2.0f * depth)));
        return steps (lv, slide);
    }

    namespace
    {
        std::vector<float> pattern16 (const char* p, float on = 1.0f)
        {
            std::vector<float> v;
            for (const char* c = p; *c; ++c)
                if (*c == 'x' || *c == 'X') v.push_back (*c == 'X' ? 1.0f : on);
                else if (*c == '.') v.push_back (0.0f);
                else if (*c == 'o') v.push_back (0.55f);
            return v;
        }

        Points sampled (std::function<float (float)> f, int n = 32)
        {
            Points pts;
            for (int i = 0; i <= n; ++i) { const float x = (float) i / (float) n; pts.push_back ({ x, f (x), 0 }); }
            normalise (pts);
            return pts;
        }

        Points randomSteps (int n, float slide)
        {
            auto& r = Random::getSystemRandom();
            std::vector<float> lv;
            for (int i = 0; i < n; ++i) lv.push_back (r.nextFloat());
            return steps (lv, slide);
        }

        using Maker = std::function<Points()>;
        struct ShapeEntry { ShapeDef def; Maker make; };

        const std::vector<ShapeEntry>& shapeTable()
        {
            static const std::vector<ShapeEntry> t = []
            {
                const float pi = MathConstants<float>::pi;
                std::vector<ShapeEntry> s;
                auto add = [&s] (const char* g, const char* n, Maker m) { s.push_back ({ { g, n }, std::move (m) }); };
                // Classic LFO / ShaperBox-style shapes
                add ("Basic", "Sine", [pi] { return sampled ([pi] (float x) { return 0.5f - 0.5f * std::cos (2.0f * pi * x); }); });
                add ("Basic", "Triangle", [] { return Points { { 0, 0, 0 }, { 0.5f, 1, 0 }, { 1, 0, 0 } }; });
                add ("Basic", "Saw Up", [] { return Points { { 0, 0, 0 }, { 1, 1, 0 } }; });
                add ("Basic", "Saw Down", [] { return Points { { 0, 1, 0 }, { 1, 0, 0 } }; });
                add ("Basic", "Square", [] { return steps ({ 1, 0 }); });
                add ("Basic", "Pulse 25%", [] { return gate ({ 1 }, 0.25f); });
                add ("Basic", "S-Curve", [] { return Points { { 0, 0, 0.6f }, { 0.5f, 0.5f, -0.6f }, { 1, 1, 0 } }; });
                add ("Basic", "Bounce", [pi] { return sampled ([pi] (float x) { return std::abs (std::sin (2.0f * pi * x)); }); });
                add ("ShaperBox-style", "Sidechain Pump", [] { return Points { { 0, 0, -0.7f }, { 0.55f, 1, 0 }, { 1, 1, 0 } }; });
                add ("ShaperBox-style", "Exp Rise", [] { return Points { { 0, 0, 0.7f }, { 1, 1, 0 } }; });
                add ("ShaperBox-style", "Exp Fall", [] { return Points { { 0, 1, -0.7f }, { 1, 0, 0 } }; });
                add ("ShaperBox-style", "Gate 16", [] { return gate (std::vector<float> (16, 1.0f), 0.55f); });
                add ("ShaperBox-style", "Gate 8", [] { return gate (std::vector<float> (8, 1.0f), 0.6f); });
                add ("ShaperBox-style", "Offbeat 8", [] { return gate ({ 0, 1, 0, 1, 0, 1, 0, 1 }, 0.7f); });
                add ("ShaperBox-style", "Dotted 3-3-2", [] { return gate (pattern16 ("x..x..x.x..x..x."), 0.6f); });
                add ("ShaperBox-style", "Triplet 12", [] { return gate (std::vector<float> (12, 1.0f), 0.5f); });
                add ("ShaperBox-style", "Chop & Fade", [] { return Points { { 0, 1, -0.5f }, { 0.25f, 0, 0 }, { 0.25f, 1, -0.5f }, { 0.5f, 0, 0 },
                                                                            { 0.5f, 1, -0.5f }, { 0.75f, 0, 0 }, { 0.75f, 1, -0.3f }, { 1, 0.2f, 0 } }; });
                add ("ShaperBox-style", "Stairs Up 4", [] { return steps ({ 0.0f, 0.33f, 0.66f, 1.0f }); });
                add ("ShaperBox-style", "Stairs Down 4", [] { return steps ({ 1.0f, 0.66f, 0.33f, 0.0f }); });
                add ("ShaperBox-style", "Random Steps 8", [] { return randomSteps (8, 0.0f); });
                add ("ShaperBox-style", "Random Steps 16", [] { return randomSteps (16, 0.0f); });
                add ("ShaperBox-style", "Random Smooth", [] { return randomSteps (8, 1.0f); });
                // HALion Sonic Step Modulator / Trance Gate style: steps with a slope between them
                add ("HALion-style", "Step Mod: Up 8", [] { return steps ({ 0, .14f, .29f, .43f, .57f, .71f, .86f, 1 }, 0.35f); });
                add ("HALion-style", "Step Mod: Down 8", [] { return steps ({ 1, .86f, .71f, .57f, .43f, .29f, .14f, 0 }, 0.35f); });
                add ("HALion-style", "Step Mod: Zigzag", [] { return steps ({ 0, 1, .2f, .8f, .4f, .6f, .3f, .9f }, 0.25f); });
                add ("HALion-style", "Step Mod: Random Slope", [] { return randomSteps (16, 0.4f); });
                add ("HALion-style", "Trance Gate: Classic", [] { return gate (pattern16 ("x.xx.xx.x.xx.xxx"), 0.8f); });
                add ("HALion-style", "Trance Gate: Syncopated", [] { return gate (pattern16 ("x..x..x..x..x.x."), 0.85f); });
                add ("HALion-style", "Trance Gate: Accents", [] { return gate (pattern16 ("XoxoXoxoXoxoXoxX", 0.75f), 0.9f); });
                add ("HALion-style", "Trance Gate: Sparse", [] { return gate (pattern16 ("x...x.x....x..x."), 0.9f); });
                add ("HALion-style", "Trance Gate: Gallop", [] { return gate (pattern16 ("x.xxx.xxx.xxx.xx"), 0.75f); });
                add ("HALion-style", "Trance Gate: Offbeat Accent", [] { return gate (pattern16 ("oXoXoXoXoXoXoXoX", 0.45f), 0.85f); });
                add ("HALion-style", "Trance Gate: Dotted", [] { return gate (pattern16 ("x..x..x..x..x..x"), 0.85f); });
                add ("HALion-style", "Trance Gate: Half-Time", [] { return gate (pattern16 ("x.......x...x..."), 0.9f); });
                add ("HALion-style", "Trance Gate: Stutter End", [] {
                    std::vector<float> v; for (int i = 0; i < 32; ++i) v.push_back (i < 24 ? (i % 4 < 2 ? 1.0f : 0.0f) : (i % 2 == 0 ? 1.0f : 0.0f));
                    return gate (v, 1.0f); });
                add ("HALion-style", "Step Mod: Octaves", [] { return steps ({ .5f, 1, .5f, 0, .5f, 1, 1, .5f }); });
                add ("HALion-style", "Step Mod: Minor Arp", [] { return semitoneSteps ({ 0, 3, 7, 12, 7, 3, 0, -5 }, 12.0f); });
                add ("HALion-style", "Step Mod: Fifths", [] { return semitoneSteps ({ 0, 7, 12, 7, 0, -5, 0, 7 }, 12.0f); });
                add ("HALion-style", "Step Mod: Up/Down 16", [] {
                    std::vector<float> v; for (int i = 0; i < 16; ++i) v.push_back (i < 8 ? i / 7.0f : (15 - i) / 7.0f);
                    return steps (v); });
                add ("HALion-style", "Step Mod: Alternate", [] { return steps ({ 1, 0, .85f, .15f, .7f, .3f, .55f, .45f }); });
                add ("HALion-style", "Step Mod: 3-Step Cycle", [] {
                    std::vector<float> v; const float c[] = { .2f, .6f, 1 }; for (int i = 0; i < 16; ++i) v.push_back (c[i % 3]);
                    return steps (v); });
                add ("HALion-style", "LFO: Log", [] { return Points { { 0, 0, -0.6f }, { 1, 1, 0 } }; });
                add ("HALion-style", "LFO: Pulse", [] { return gate ({ 1 }, 0.5f); });
                add ("HALion-style", "LFO: S&H 1", [] { return randomSteps (16, 0.0f); });
                add ("HALion-style", "LFO: S&H 2", [] { return randomSteps (16, 1.0f); });

                add ("ShaperBox-style", "Sidechain Soft", [] { return Points { { 0, .3f, -0.4f }, { 0.7f, 1, 0 }, { 1, 1, 0 } }; });
                add ("ShaperBox-style", "Sidechain Hard", [] { return Points { { 0, 0, -0.85f }, { 0.35f, 1, 0 }, { 1, 1, 0 } }; });
                add ("ShaperBox-style", "Double Pump", [] { return Points { { 0, 0, -0.7f }, { .3f, 1, 0 }, { .5f, 1, 0 }, { .5f, 0, -0.7f }, { .8f, 1, 0 }, { 1, 1, 0 } }; });
                add ("ShaperBox-style", "Reverse Swell", [] { return Points { { 0, 0, 0.8f }, { 0.95f, 1, 0 }, { 0.95f, 0, 0 }, { 1, 0, 0 } }; });
                add ("ShaperBox-style", "Pluck", [] { return Points { { 0, 1, -0.9f }, { 1, 0, 0 } }; });
                add ("ShaperBox-style", "Tremolo Sine", [pi] { return sampled ([pi] (float x) { return 0.5f - 0.5f * std::cos (8.0f * pi * x); }, 64); });
                add ("ShaperBox-style", "Tremolo Square", [] { return steps ({ 1, 0, 1, 0, 1, 0, 1, 0 }); });
                add ("ShaperBox-style", "Pulse 12.5%", [] { return gate ({ 1 }, 0.125f); });
                add ("ShaperBox-style", "Half-Time Gate", [] { return gate (pattern16 ("x.....x.....x..."), 0.9f); });
                add ("ShaperBox-style", "Build-Up", [] { return gate (pattern16 ("x.......x.......x...x...x.x.xxxx"), 0.55f); });
                add ("ShaperBox-style", "Bounce Decay", [pi] { return sampled ([pi] (float x) {
                    const float starts[] = { 0, .3f, .52f, .68f, .8f, .9f, 1 }; const float h[] = { 1, .7f, .5f, .35f, .25f, .18f };
                    for (int i = 0; i < 6; ++i) if (x < starts[i + 1]) return h[i] * std::sin (pi * (x - starts[i]) / (starts[i + 1] - starts[i]));
                    return 0.0f; }, 128); });
                add ("ShaperBox-style", "Euclid 3/8", [] { return gate (euclid (3, 8), 0.7f); });
                add ("ShaperBox-style", "Euclid 5/16", [] { return gate (euclid (5, 16), 0.7f); });
                add ("ShaperBox-style", "Euclid 7/16", [] { return gate (euclid (7, 16), 0.7f); });
                add ("ShaperBox-style", "Euclid 5/12", [] { return gate (euclid (5, 12), 0.7f); });

                add ("Pitch & Motion", "Tape Stop", [] { return Points { { 0, .5f, 0 }, { .5f, .5f, 0.6f }, { 1, 0, 0 } }; });
                add ("Pitch & Motion", "Dive", [] { return Points { { 0, .5f, 0.5f }, { 1, 0, 0 } }; });
                add ("Pitch & Motion", "Rise", [] { return Points { { 0, .5f, 0.5f }, { 1, 1, 0 } }; });
                add ("Pitch & Motion", "Octave Jump", [] { return steps ({ .5f, 1 }); });
                add ("Pitch & Motion", "Vinyl Wobble", [pi] { return sampled ([pi] (float x) { return 0.5f + 0.1f * std::sin (4.0f * pi * x); }); });
                add ("Pitch & Motion", "Scratch", [] { return Points { { 0, .5f, 0 }, { .125f, .8f, 0 }, { .25f, .5f, 0 }, { .375f, .8f, 0 }, { .5f, .5f, 0 },
                                                                       { .625f, .2f, 0 }, { .75f, .5f, 0 }, { .875f, .2f, 0 }, { 1, .5f, 0 } }; });
                add ("Pitch & Motion", "Freeze & Jump", [] { return steps ({ .5f, .5f, .5f, .5f, .8f, .8f, .2f, .5f }); });

                // ---- ShaperBox-style pitch shapes (original designs in the spirit of ShaperBox 3's Pitch categories).
                // Values are semitones; at the Pitch lane's default depth (12) the lane spans -12..+12 st.
                {
                    auto S = [] (float st) { return jlimit (0.0f, 1.0f, 0.5f + st / 24.0f); };
                    auto semis = [S] (std::vector<float> st, float slide = 0.0f)
                    { std::vector<float> v; for (float x : st) v.push_back (S (x)); return steps (v, slide); };
                    // n sawtooth ramps from lo to hi semitones, optionally getting denser towards the end
                    auto saws = [S] (int n, float lo, float hi, float bendAmt, bool accelerate)
                    {
                        Points p;
                        std::vector<float> edges;
                        float total = 0;
                        for (int i = 0; i < n; ++i) total += accelerate ? std::pow (0.82f, (float) i) : 1.0f;
                        float x = 0;
                        for (int i = 0; i < n; ++i)
                        {
                            const float w = (accelerate ? std::pow (0.82f, (float) i) : 1.0f) / total;
                            p.push_back ({ x, S (lo), bendAmt });
                            p.push_back ({ std::min (1.0f, x + w), S (hi), 0 });
                            x += w;
                        }
                        p.push_back ({ 1.0f, S (lo), 0 });
                        normalise (p);
                        return p;
                    };
                    const char* B = "ShaperBox Pitch/Basic";
                    add (B, "Unison (0 st)", [S] { return flat (S (0)); });
                    add (B, "Octave Up", [S] { return flat (S (12)); });
                    add (B, "Octave Down", [S] { return flat (S (-12)); });
                    add (B, "Fifth Up", [S] { return flat (S (7)); });
                    add (B, "Ramp Up 1 Oct", [S] { return Points { { 0, S (0), 0 }, { 1, S (12), 0 } }; });
                    add (B, "Ramp Down 1 Oct", [S] { return Points { { 0, S (0), 0 }, { 1, S (-12), 0 } }; });
                    add (B, "Triangle 1 Oct", [S] { return Points { { 0, S (-12), 0 }, { .5f, S (12), 0 }, { 1, S (-12), 0 } }; });
                    add (B, "Square Octave", [semis] { return semis ({ 0, 12 }); });
                    add (B, "Vibrato", [S, pi] { return sampled ([S, pi] (float x) { return S (0.6f * std::sin (16.0f * pi * x)); }, 96); });

                    const char* G = "ShaperBox Pitch/Glide";
                    add (G, "Glide Up 1 Oct", [S] { return Points { { 0, S (0), -0.5f }, { 1, S (12), 0 } }; });
                    add (G, "Glide Down 1 Oct", [S] { return Points { { 0, S (0), -0.5f }, { 1, S (-12), 0 } }; });
                    add (G, "Scoop In", [S] { return Points { { 0, S (-3), -0.6f }, { .12f, S (0), 0 }, { 1, S (0), 0 } }; });
                    add (G, "Fall Off", [S] { return Points { { 0, S (0), 0 }, { .6f, S (0), 0.6f }, { 1, S (-12), 0 } }; });
                    add (G, "Rise & Fall", [S] { return Points { { 0, S (0), -0.4f }, { .5f, S (7), 0.4f }, { 1, S (0), 0 } }; });
                    add (G, "Portamento Steps", [semis] { return semis ({ 0, 7, 12, 7 }, 0.45f); });
                    add (G, "Dive Bomb", [S] { return Points { { 0, S (0), 0 }, { .25f, S (0), 0.7f }, { 1, S (-24), 0 } }; });
                    add (G, "Siren", [S, pi] { return sampled ([S, pi] (float x) { return S (7.0f * std::sin (4.0f * pi * x)); }, 64); });

                    const char* P1 = "ShaperBox Pitch/Pattern 1";
                    add (P1, "Octave Bounce 8ths", [semis] { return semis ({ 0, 12, 0, 12, 0, 12, 0, 12 }); });
                    add (P1, "Fifth Bounce 8ths", [semis] { return semis ({ 0, 7, 0, 7, 0, 7, 0, 7 }); });
                    add (P1, "Off-beat Octave", [semis] { return semis ({ 0, 0, 12, 0, 0, 0, 12, 0 }); });
                    add (P1, "Up Down 8ths", [semis] { return semis ({ 0, 12, -12, 12, 0, 12, -12, 0 }); });
                    add (P1, "Root Fifth Octave", [semis] { return semis ({ 0, 7, 12, 7, 0, 7, 12, 12 }); });

                    const char* P2 = "ShaperBox Pitch/Pattern 2";
                    add (P2, "Minor 16ths", [semis] { return semis ({ 0, 3, 7, 3, 0, 3, 7, 10, 0, 3, 7, 3, 12, 10, 7, 3 }); });
                    add (P2, "Major 16ths", [semis] { return semis ({ 0, 4, 7, 4, 0, 4, 7, 11, 0, 4, 7, 4, 12, 11, 7, 4 }); });
                    add (P2, "Gallop Octaves", [semis] { return semis ({ 0, 12, 12, 0, 12, 12, 0, 12, 12, 0, 12, 12, 0, 12, 0, 12 }); });
                    add (P2, "Stutter Fifths", [semis] { return semis ({ 0, 0, 7, 7, 0, 0, 7, 12, 0, 0, 7, 7, 0, 12, 7, 0 }); });
                    add (P2, "Climbing 16ths", [semis] { return semis ({ -12, -10, -8, -7, -5, -3, -1, 0, 2, 3, 5, 7, 8, 10, 11, 12 }); });

                    const char* P3 = "ShaperBox Pitch/Pattern 3";
                    add (P3, "Triplet Octaves", [semis] { return semis ({ 0, 12, 7, 0, 12, 7, 0, 12, 7, 0, 12, 7 }); });
                    add (P3, "Dotted Fifths", [semis] { return semis ({ 0, 0, 0, 7, 7, 7, 12, 12, 0, 0, 0, 7, 7, 7, 5, 5 }); });
                    add (P3, "Syncopated Jumps", [semis] { return semis ({ 0, 0, 12, 0, 0, 7, 0, 0, 12, 0, 5, 0, 0, 12, 0, -12 }); });
                    add (P3, "3 Over 4", [semis] { return semis ({ 0, 7, 12, 0, 7, 12, 0, 7, 12, 0, 7, 12, 0, 7, 12, 0 }); });
                    add (P3, "Call & Response", [semis] { return semis ({ 0, 3, 5, 7, 0, 0, 0, 0, 12, 10, 7, 5, -12, -12, -12, -12 }); });

                    const char* A = "ShaperBox Pitch/Arp";
                    add (A, "Minor Up", [semis] { return semis ({ 0, 3, 7, 12, 0, 3, 7, 12 }); });
                    add (A, "Minor Down", [semis] { return semis ({ 12, 7, 3, 0, 12, 7, 3, 0 }); });
                    add (A, "Minor Up-Down", [semis] { return semis ({ 0, 3, 7, 12, 15, 12, 7, 3 }); });
                    add (A, "Major Up", [semis] { return semis ({ 0, 4, 7, 12, 0, 4, 7, 12 }); });
                    add (A, "Major Up-Down", [semis] { return semis ({ 0, 4, 7, 12, 16, 12, 7, 4 }); });
                    add (A, "Sus4", [semis] { return semis ({ 0, 5, 7, 12, 7, 5, 0, -5 }); });
                    add (A, "Minor 7th", [semis] { return semis ({ 0, 3, 7, 10, 12, 10, 7, 3 }); });
                    add (A, "Octaves x3", [semis] { return semis ({ -12, 0, 12, -12, 0, 12, -12, 0, 12, -12, 0, 12 }); });
                    add (A, "Pentatonic Run", [semis] { return semis ({ 0, 3, 5, 7, 10, 12, 15, 17, 19, 17, 15, 12, 10, 7, 5, 3 }); });

                    const char* Ge = "ShaperBox Pitch/Gentle";
                    add (Ge, "Gentle Vibrato", [S, pi] { return sampled ([S, pi] (float x) { return S (0.25f * std::sin (12.0f * pi * x)); }, 96); });
                    add (Ge, "Slow Wobble", [S, pi] { return sampled ([S, pi] (float x) { return S (1.0f * std::sin (2.0f * pi * x)); }); });
                    add (Ge, "Drift", [S] { return Points { { 0, S (0), 0.3f }, { .4f, S (0.6f), -0.3f }, { .7f, S (-0.4f), 0.3f }, { 1, S (0), 0 } }; });
                    add (Ge, "Tape Wow", [S, pi] { return sampled ([S, pi] (float x) { return S (0.4f * std::sin (2.0f * pi * x) + 0.15f * std::sin (14.0f * pi * x)); }, 96); });
                    add (Ge, "Soft Scoop", [S] { return Points { { 0, S (-1), -0.5f }, { .2f, S (0), 0 }, { 1, S (0), 0 } }; });
                    add (Ge, "Lazy Fifth Glide", [S] { return Points { { 0, S (0), 0 }, { .5f, S (0), 0.2f }, { .9f, S (7), 0 }, { 1, S (7), 0 } }; });

                    const char* X = "ShaperBox Pitch/Extreme";
                    add (X, "Flat", [S] { return flat (S (0)); });
                    add (X, "Fall Off", [S] { return Points { { 0, S (0), 0.2f }, { .55f, S (3), 0.6f }, { 1, S (-12), 0 } }; });
                    add (X, "Saw Zigzag", [saws] { return saws (6, -2, 8, 0.0f, false); });
                    add (X, "Saw Rush", [saws] { return saws (6, 6, -6, 0.0f, false); });
                    add (X, "Accelerating Saws", [saws] { return saws (14, -4, 12, 0.3f, true); });
                    add (X, "Buzz Saws", [saws] { return saws (16, -12, 12, 0.0f, false); });
                    add (X, "Random Spikes", [S] {
                        auto& r = Random::getSystemRandom(); Points p;
                        for (int i = 0; i <= 24; ++i) p.push_back ({ i / 24.0f, S ((r.nextFloat() * 2 - 1) * 12.0f), 0 });
                        normalise (p); return p; });
                    add (X, "Spike Climb", [S] {
                        auto& r = Random::getSystemRandom(); Points p;
                        for (int i = 0; i <= 24; ++i) { const float base = -10.0f + 20.0f * i / 24.0f;
                            p.push_back ({ i / 24.0f, S (base + (i % 2 ? 1 : -1) * (2.0f + r.nextFloat() * 5.0f)), 0 }); }
                        normalise (p); return p; });
                    add (X, "Glitch Burst", [S] {
                        auto& r = Random::getSystemRandom(); std::vector<float> v;
                        for (int i = 0; i < 32; ++i) v.push_back (i < 20 ? S ((float) (r.nextInt (5) - 2) * 12.0f)
                                                                         : S (24.0f - 36.0f * (float) (i - 20) / 11.0f + (float) (r.nextInt (3) - 1) * 5.0f));
                        return steps (v); });
                }
                return s;
            }();
            return t;
        }
    }

    const std::vector<ShapeDef>& shapes()
    {
        static const std::vector<ShapeDef> d = [] { std::vector<ShapeDef> v; for (auto& e : shapeTable()) v.push_back (e.def); return v; }();
        return d;
    }

    Points makeShape (int i)
    {
        const auto& t = shapeTable();
        return isPositiveAndBelow (i, (int) t.size()) ? t[(size_t) i].make() : flat (0.5f);
    }

    //==============================================================================
    const std::vector<PresetDef>& factoryPresets()
    {
        static const std::vector<PresetDef> presets = []
        {
            const float pi = MathConstants<float>::pi;
            std::vector<PresetDef> v;
            auto lane = [] (Points pts, const char* rate, const char* grid = "1/16", float depth = -1.0f, float smooth = 0.0f)
            {
                LaneSettings s;
                s.on = true; s.points = std::move (pts);
                s.rate = rateIndex (rate); s.grid = gridIndex (grid);
                s.depth = depth; s.smooth = smooth;
                return s;
            };
            auto add = [&v] (const char* group, const char* name, std::vector<std::pair<int, LaneSettings>> lanes, float swing = 0.0f)
            {
                PresetDef d { group, name, {} };
                d.pattern.swing = swing;
                for (auto& [l, s] : lanes)
                {
                    if (s.depth < 0.0f) s.depth = defaultDepth (l);
                    d.pattern.lanes[(size_t) l] = s;
                }
                v.push_back (std::move (d));
            };
            auto sine = [pi] { return sampled ([pi] (float x) { return 0.5f - 0.5f * std::cos (2.0f * pi * x); }); };
            const auto pump = Points { { 0, 0, -0.7f }, { 0.55f, 1, 0 }, { 1, 1, 0 } };
            const auto g16 = std::vector<float> (16, 1.0f);

            // ---- full sound designs: set the grain engine as well as the rhythm
            {
                auto free = [&] (Points pts, float hz, float depth, float smooth)
                {
                    auto s = lane (std::move (pts), "Free (Hz)", "1/16", depth, smooth);
                    s.hz = hz;
                    return s;
                };
                add ("Sound Designs", "Reese Maker", {
                    // slow "talking" low-pass movement, gentle drift through the sample, a touch of stereo motion
                    { Filter,   free (sine(), 0.23f, 1.6f, 40.0f) },
                    { Position, free (sine(), 0.07f, 0.08f, 120.0f) },
                    { Pan,      free (sine(), 0.41f, 0.15f, 60.0f) } });
                v.back().sound = {
                    { "scanMode", 0.0f },        // Freeze: a steady tone from one spot of any sample
                    { "spray", 0.015f },
                    { "size", 85.0f },
                    { "density", 120.0f },       // dense overlap turns any sample into a sustained tone
                    { "window", 0.0f },          // Smooth
                    { "reverse", 0.0f },
                    { "pitch", -12.0f },         // bass register
                    { "fine", 0.0f },
                    { "pitchRandom", 0.0f },
                    { "detune", 24.0f },         // two layers ~24 cents apart: the Reese beating
                    { "keyTrack", 1.0f },
                    { "panSpread", 0.12f },
                    { "width", 0.55f },          // keep the low end fairly centred
                    { "attack", 0.006f },
                    { "decay", 0.3f },
                    { "sustain", 1.0f },
                    { "release", 0.25f },
                    { "filterType", 1.0f },      // Low-pass
                    { "cutoff", 950.0f },
                    { "resonance", 0.35f },
                    { "volume", -4.0f },
                    { "rhythmMode", 1.0f } };    // Retrigger: the movement restarts with each new note
            }

            // ---- moving the playhead
            add ("Playhead", "Jump Around 16ths", {
                { Position, lane (steps ({ .5f, .5f, .8f, .2f, .5f, .65f, .1f, .9f, .5f, .5f, .3f, .7f, .95f, .4f, .15f, .6f }), "1 bar") },
                { Volume,   lane (gate (g16, 0.9f), "1 bar", "1/16", 0.5f) } });
            add ("Playhead", "Stutter Repeat", {
                { Position, lane (steps ({ .5f, .5f, .5f, .5f, .62f, .62f, .5f, .5f, .75f, .75f, .75f, .75f, .5f, .38f, .5f, .25f }), "1 bar") },
                { Volume,   lane (gate (g16, 0.7f), "1 bar") } });
            add ("Playhead", "Tape Scrub", {
                { Position, lane (Points { { 0, .3f, .4f }, { .5f, .7f, -.4f }, { 1, .3f, 0 } }, "1/2") },
                { Pitch,    lane (sine(), "1/2", "1/16", 1.0f, 0.0f) } });
            add ("Playhead", "Reverse Skip 1/8 D", {
                { Position, lane (Points { { 0, 1, 0 }, { 1, 0, 0 } }, "1/8 D", "1/16", 0.25f) } });
            add ("Playhead", "Triplet Jumps", {
                { Position, lane (steps ({ .5f, .5f, .7f, .3f, .5f, .9f, .5f, .5f, .2f, .6f, .8f, .4f }), "1 bar", "1/8 T") },
                { Volume,   lane (gate (std::vector<float> (12, 1.0f), 0.75f), "1 bar", "1/8 T") } });
            add ("Playhead", "Slow Drift 4 Bars", {
                { Position, lane (sine(), "4 bars", "1/4", 1.0f, 80.0f) } });
            add ("Playhead", "Dotted Re-Trigger", {
                { Position, lane (steps (pattern16 ("x..o..x.o..x..o."), 0.0f), "1 bar", "1/16", 0.6f) },
                { Volume,   lane (gate (pattern16 ("x..x..x.x..x..x."), 0.75f), "1 bar") } });

            // ---- pitch rhythms
            add ("Pitch", "Minor Arp 1/16", {
                { Pitch,  lane (semitoneSteps ({ 0, 3, 7, 12, 7, 3, 0, -5, 0, 3, 7, 12, 15, 12, 7, 3 }, 24.0f), "1 bar", "1/16", 24.0f) },
                { Volume, lane (gate (g16, 0.8f), "1 bar") } });
            add ("Pitch", "Octave Bounce 1/8", {
                { Pitch, lane (semitoneSteps ({ 0, 12 }, 12.0f), "1/4", "1/8", 12.0f) } });
            add ("Pitch", "Fifths & Octaves", {
                { Pitch,  lane (semitoneSteps ({ 0, 7, 12, 7, 0, 7, 12, 19 }, 24.0f), "1 bar", "1/8", 24.0f) },
                { Volume, lane (gate (std::vector<float> (8, 1.0f), 0.85f), "1 bar", "1/8") } });
            add ("Pitch", "Dotted Pitch Hops", {
                { Pitch,  lane (semitoneSteps ({ 0, 0, 0, 7, 7, 7, 12, 12, 0, 0, 0, 5, 5, 5, 10, 10 }, 12.0f), "1 bar", "1/16", 12.0f) },
                { Volume, lane (gate (pattern16 ("x..x..x.x..x..x."), 0.8f), "1 bar") } });
            add ("Pitch", "Riser 2 Bars", {
                { Pitch,  lane (Points { { 0, .5f, .5f }, { 1, 1, 0 } }, "2 bars", "1/4", 12.0f) },
                { Filter, lane (Points { { 0, .3f, .3f }, { 1, 1, 0 } }, "2 bars", "1/4", 5.0f) } });
            add ("Pitch", "Glide Sequence", {
                { Pitch, lane (semitoneSteps ({ 0, 5, 7, 3, 10, 7, 12, 5 }, 12.0f), "1 bar", "1/8", 12.0f, 60.0f) } });
            add ("Pitch", "Triplet Trill", {
                { Pitch, lane (semitoneSteps ({ 0, 2, 0, 3, 0, 2 }, 12.0f), "1/2", "1/8 T", 12.0f) } });

            // ---- filter rhythms
            add ("Filter", "Wobble 1/8", { { Filter, lane (sine(), "1/8", "1/16", 5.0f) } });
            add ("Filter", "Wobble 1/8 T", { { Filter, lane (sine(), "1/8 T", "1/16 T", 5.0f) } });
            add ("Filter", "Dotted Sweep", { { Filter, lane (Points { { 0, 1, -0.4f }, { 1, 0, 0 } }, "1/4 D", "1/16", 6.0f) } });
            add ("Filter", "Random Steps 16", {
                { Filter, lane (steps ({ .9f, .4f, .7f, .2f, 1, .5f, .3f, .8f, .6f, .1f, .9f, .4f, .7f, .3f, 1, .5f }), "1 bar", "1/16", 5.0f, 8.0f) } });
            add ("Filter", "Pumping Filter 1/4", {
                { Filter, lane (pump, "1/4", "1/16", 4.0f) },
                { Volume, lane (pump, "1/4", "1/16", 0.6f) } });
            add ("Filter", "Half-Bar Opener", { { Filter, lane (Points { { 0, 0, 0.6f }, { 1, 1, 0 } }, "1/2", "1/8", 6.0f) } });

            // ---- volume gates
            add ("Gate", "Trance Gate 16ths", { { Volume, lane (gate (pattern16 ("x.xx.xx.x.xx.xxx"), 0.8f), "1 bar") } });
            add ("Gate", "Sidechain Pump", { { Volume, lane (pump, "1/4", "1/16", 0.9f) } });
            add ("Gate", "Dotted Chop", { { Volume, lane (gate ({ 1 }, 0.6f), "1/8 D", "1/16") } });
            add ("Gate", "Triplet Chop", { { Volume, lane (gate ({ 1 }, 0.55f), "1/8 T", "1/16 T") } });
            add ("Gate", "Swing Gate", { { Volume, lane (gate (g16, 0.6f), "1 bar") } }, 0.35f);

            // ---- combinations
            add ("Combo", "Glitch Machine", {
                { Position, lane (steps ({ .5f, .5f, .1f, .5f, .8f, .8f, .5f, .3f, .5f, .95f, .5f, .5f, .2f, .6f, .6f, .4f }), "1 bar") },
                { Pitch,    lane (semitoneSteps ({ 0, 0, 12, 0, -12, 0, 7, 0, 0, 0, 12, 0, 0, -5, 0, 19 }, 24.0f), "1 bar", "1/16", 24.0f) },
                { Filter,   lane (steps ({ 1, .6f, .9f, .4f, 1, .8f, .3f, 1, .7f, 1, .5f, .9f, 1, .4f, .8f, .6f }), "1 bar", "1/16", 4.0f) },
                { Volume,   lane (gate (pattern16 ("x.xxx.xx.xxx.x.x"), 0.85f), "1 bar") } });
            add ("Combo", "Cloud Motion", {
                { Position, lane (sine(), "4 bars", "1/4", 0.6f, 100.0f) },
                { Pan,      lane (Points { { 0, 0, 0 }, { .5f, 1, 0 }, { 1, 0, 0 } }, "1 bar", "1/8", 0.8f) },
                { Density,  lane (Points { { 0, .2f, 0 }, { .5f, .9f, 0 }, { 1, .2f, 0 } }, "2 bars", "1/8", 2.0f) } });
            add ("Combo", "Stereo Ping-Pong", {
                { Pan,    lane (steps ({ 0, 1 }), "1/4", "1/8", 1.0f, 5.0f) },
                { Volume, lane (gate (std::vector<float> (8, 1.0f), 0.7f), "1 bar", "1/8") } });
            add ("Combo", "Density Bursts", {
                { Density, lane (steps ({ 1, .2f, .2f, .8f, .2f, .2f, 1, .2f }), "1 bar", "1/8", 3.0f) },
                { Volume,  lane (gate ({ 1, .6f, .6f, 1, .6f, .6f, 1, .6f }, 1.0f), "1 bar", "1/8") } });

            // ---- HALion Sonic flavoured (step modulator with slope + trance gate)
            add ("HALion-style", "Step Mod Arp", {
                { Pitch,  lane (semitoneSteps ({ 0, 12, 7, 3, 0, 12, 10, 7 }, 12.0f), "1 bar", "1/8", 12.0f) },
                { Filter, lane (steps ({ .3f, .9f, .5f, 1, .4f, .8f, .6f, 1 }, 0.4f), "1 bar", "1/8", 4.0f) },
                { Volume, lane (gate (pattern16 ("XoxoXoxoXoxoXoxX", 0.75f), 0.9f), "1 bar") } });
            add ("HALion-style", "Trance Gate + Filter", {
                { Volume, lane (gate (pattern16 ("x.xx.xx.x.xx.xxx"), 0.8f), "1 bar") },
                { Filter, lane (Points { { 0, .2f, .3f }, { 1, 1, 0 } }, "2 bars", "1/16", 5.0f) } });
            add ("HALion-style", "Slope Sequence", {
                { Position, lane (steps ({ .2f, .6f, .4f, .9f, .1f, .7f, .5f, .3f }, 0.5f), "1 bar", "1/8", 0.5f) },
                { Pitch,    lane (semitoneSteps ({ 0, 3, 5, 7 }, 12.0f), "1/2", "1/8", 12.0f, 40.0f) } });
            auto sloped = [] (LaneSettings s, int mode, float amount) { s.slope = mode; s.slopeAmount = amount; return s; };

            // ---- grain trigger lane: grains only fire on the drawn hits
            add ("Trigger", "16th Grains", { { Trigger, lane (flat (1.0f), "1 bar", "1/16", 1.0f) } });
            add ("Trigger", "Euclid 5/16 Grains", {
                { Trigger, lane (steps (euclid (5, 16)), "1 bar", "1/16", 1.0f) },
                { Pitch,   lane (semitoneSteps ({ 0, 0, 7, 0, 12, 0, 0, 5, 0, 0, 7, 0, 0, 12, 0, 3 }, 12.0f), "1 bar", "1/16", 12.0f) } });
            add ("Trigger", "Ratchet Rolls", {
                { Trigger, lane (steps (pattern16 ("x...x...x.x.xxxx")), "1 bar", "1/16", 2.0f) },
                { Volume,  lane (Points { { 0, .6f, 0.5f }, { 1, 1, 0 } }, "1 bar", "1/16", 0.6f) } });
            add ("Trigger", "Triplet Grains", {
                { Trigger,  lane (flat (1.0f), "1 bar", "1/8 T", 1.0f) },
                { Position, lane (steps ({ .5f, .6f, .7f, .5f, .3f, .4f, .5f, .8f, .5f, .2f, .5f, .9f }), "1 bar", "1/8 T", 0.6f) } });
            add ("Trigger", "Sparse Plucks", {
                { Trigger, lane (steps (pattern16 ("x.....x...x.....")), "1 bar", "1/16", 1.0f) },
                { Filter,  lane (Points { { 0, 1, -0.8f }, { 1, .2f, 0 } }, "1/4 D", "1/16", 5.0f) } });
            add ("Trigger", "Dotted Grain Echo", {
                { Trigger, lane (steps (pattern16 ("x..x..x..x..x..x")), "1 bar", "1/16", 1.0f) },
                { Pan,     lane (steps ({ .2f, .8f, .3f, .7f, .4f, .6f }), "1 bar", "1/16", 1.0f) } });

            // ---- more HALion-style slope presets
            add ("HALion-style", "Sloped Trance Gate", {
                { Volume, sloped (lane (gate (pattern16 ("x.xx.xx.x.xx.xxx"), 0.8f), "1 bar"), SlopeAll, 0.35f) } });
            add ("HALion-style", "Rising Filter Slopes", {
                { Filter, sloped (lane (steps ({ .2f, .5f, .3f, .9f, .1f, .6f, .4f, 1 }), "1 bar", "1/8", 5.0f), SlopeRising, 0.9f) } });
            add ("HALion-style", "Falling Pitch Slopes", {
                { Pitch, sloped (lane (semitoneSteps ({ 12, 7, 5, 0, 12, 10, 7, 3 }, 12.0f), "1 bar", "1/8", 12.0f), SlopeFalling, 0.6f) } });
            add ("HALion-style", "Free LFO Drift", {
                { Position, [&] { auto s = lane (sine(), "Free (Hz)", "1/16", 0.4f, 0.0f); s.hz = 0.15f; return s; }() },
                { Filter,   [&] { auto s = lane (sine(), "Free (Hz)", "1/16", 3.0f, 0.0f); s.hz = 0.37f; return s; }() } });

            // ---- more ShaperBox-style
            add ("Gate", "Euclid 5/16 Chop", { { Volume, lane (gate (euclid (5, 16), 0.7f), "1 bar") } });
            add ("Gate", "Build-Up 1 Bar", { { Volume, lane (gate (pattern16 ("x.......x.......x...x...x.x.xxxx"), 0.55f), "2 bars", "1/16") } });
            add ("Playhead", "Tape Stop", {
                { Pitch,    lane (Points { { 0, .5f, 0 }, { .5f, .5f, 0.6f }, { 1, 0, 0 } }, "1 bar", "1/16", 24.0f) },
                { Position, lane (Points { { 0, .5f, 0 }, { .5f, .5f, -0.5f }, { 1, .4f, 0 } }, "1 bar", "1/16", 0.4f) } });
            return v;
        }();
        return presets;
    }

    //==============================================================================
    Modulator::Modulator()
    {
        for (int l = 0; l < NumLanes; ++l)
        {
            for (auto& v : tables[(size_t) l]) v.store (neutralY (l), std::memory_order_relaxed);
            phase[(size_t) l].store (0.0f);
            value[(size_t) l].store (neutralY (l));
        }
    }

    void Modulator::prepare (double sr) { sampleRate = sr > 0 ? sr : 44100.0; reset(); }
    void Modulator::reset() { primed.fill (false); lastTriggerSlot = -1; }

    void Modulator::collectTriggers (double beat, double beatsPerSample, int samples, const LaneRuntime& rt,
                                     float swing, std::vector<int>& out)
    {
        if (! rt.on) { lastTriggerSlot = -1; return; }
        const int nSteps = jmax (1, rt.gridSteps);
        const int repeats = jlimit (1, 8, roundToInt (rt.depth));
        const double cycle = std::max (1.0e-6, rt.cycleBeats);
        for (int i = 0; i < samples; ++i)
        {
            const double b = beat + i * beatsPerSample;
            const double cycleIndex = std::floor (b / cycle);
            const float ph = (float) (b / cycle - cycleIndex);
            const float warped = applySwing (ph, nSteps, swing);
            const long long sub = (long long) std::floor (warped * (float) (nSteps * repeats));
            const long long slot = (long long) cycleIndex * nSteps * repeats + sub;
            if (slot != lastTriggerSlot)
            {
                lastTriggerSlot = slot;
                const int cell = (int) (sub / repeats);
                if (lookup (Trigger, ((float) cell + 0.5f) / (float) nSteps) > 0.5f)
                    out.push_back (sub % repeats == 0 ? i : -(i + 1));   // repeats inside a cell are marked negative
            }
        }
    }

    void Modulator::setTable (int l, const Points& pts)
    {
        if (! isPositiveAndBelow (l, (int) NumLanes)) return;
        auto& t = tables[(size_t) l];
        for (int i = 0; i <= kTable; ++i)
            t[(size_t) i].store (evaluate (pts, (float) i / (float) kTable), std::memory_order_relaxed);
    }

    float Modulator::lookup (int l, float x) const noexcept
    {
        const float pos = jlimit (0.0f, 1.0f, x) * (float) kTable;
        const int i = jmin ((int) pos, kTable - 1);
        const float f = pos - (float) i;
        const auto& t = tables[(size_t) l];
        const float a = t[(size_t) i].load (std::memory_order_relaxed);
        const float b = t[(size_t) i + 1].load (std::memory_order_relaxed);
        return a + (b - a) * f;
    }

    Modulation Modulator::compute (double beat, const std::array<LaneRuntime, NumLanes>& lanes,
                                   float swing, bool pitchSnap, int samples)
    {
        Modulation m;
        for (int l = 0; l < NumLanes; ++l)
        {
            const auto& rt = lanes[(size_t) l];
            double ph = beat / std::max (1.0e-6, rt.cycleBeats);
            ph -= std::floor (ph);
            phase[(size_t) l].store ((float) ph, std::memory_order_relaxed);

            if (! rt.on)
            {
                primed[(size_t) l] = false;
                value[(size_t) l].store (neutralY (l), std::memory_order_relaxed);
                continue;
            }

            float target = lookup (l, applySwing ((float) ph, rt.gridSteps, swing));
            if (l == Pitch && pitchSnap && rt.depth > 0.0f)
                target = 0.5f + (float) std::round ((target - 0.5f) * 2.0f * rt.depth) / (2.0f * rt.depth);

            float& sm = smoothed[(size_t) l];
            float& sm2 = smoothed2[(size_t) l];
            if (! primed[(size_t) l]) { sm = sm2 = target; }
            else if (rt.autoSmooth)
            {
                // Smooth: two cascaded followers give an S-shaped glide with no corner at its start;
                // the bigger the jump, the longer the glide (up to ~40 ms), small moves stay quick
                const float jump = std::abs (target - sm2);
                const float tauMs = std::max (rt.smoothMs * 0.5f, 1.0f + 9.0f * std::min (1.0f, jump * 1.5f));
                const float a = std::exp (-(float) samples / (float) (sampleRate * tauMs * 0.001));
                sm  = target + (sm - target) * a;
                sm2 = sm + (sm2 - sm) * a;
            }
            else if (rt.smoothMs > 0.5f)
            {
                const float a = std::exp (-(float) samples / (float) (sampleRate * rt.smoothMs * 0.001));
                sm = target + (sm - target) * a;
                sm2 = sm;
            }
            else
                sm = sm2 = target;
            primed[(size_t) l] = true;

            const float v = sm2;
            value[(size_t) l].store (v, std::memory_order_relaxed);

            switch (l)
            {
                case Volume:   m.volume  *= 1.0f - jlimit (0.0f, 1.0f, rt.depth) * (1.0f - v); break;
                case Position: m.position += (v - 0.5f) * rt.depth; break;
                case Pitch:    m.pitch   += (v - 0.5f) * 2.0f * rt.depth; break;
                case Filter:   m.cutoff  += -(1.0f - v) * rt.depth; break;
                case Pan:      m.pan     += (v - 0.5f) * 2.0f * rt.depth; break;
                case Density:  m.density *= std::pow (2.0f, (v - 0.5f) * 2.0f * rt.depth); break;
                case Trigger:  m.triggerMode = true; break;
                default: break;
            }
        }
        return m;
    }
}
