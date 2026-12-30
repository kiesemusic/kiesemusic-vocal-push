// KieseMusic Chord Detector – Songteil-Erkennung (Intro, Verse, Pre-Chorus, Chorus, Post-Chorus, Bridge, Solo,
// Interlude, Outro) nach dem KieseMusic-Regelwerk aus dem KM Mix Assistant (MA.structure), übertragen von Lua.
// Unterschied zum Mix Assistant: dort gibt es einzelne Spuren (Gesang, Kick, Bass …), hier nur EIN Audiosignal.
// Die Rollen werden deshalb aus dem Signal geschätzt: Gesang = deutlich herausragende Melodie (nur bei kompletten
// Songs), Drums = Anteil Schlagzeug (HPSS), Kick = tiefe Einsätze, Bass = Bass-Tonaktivität.
// Ablauf: Schläge -> Takte (wo ist die "1") -> Merkmale je Takt -> Ähnlichkeitsmatrix -> Grenzen -> Familien
//         -> Funktion (Wiederholung + Position + Kontext) -> Namen
#pragma once
#include "KMChordsFull.h"
#include <string>
#include <vector>
#include <array>
#include <map>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cctype>

namespace km::songparts
{
    struct Part
    {
        double start = 0, end = 0;     // Bilder (10 ms) der Aufnahme
        std::string name;              // z. B. "Verse 1", "Chorus 2", "Intro", "" = unsicher (Teil ja, Name nein)
        std::string kind;              // Intro, Verse, Pre-Chorus, Chorus, Post-Chorus, Bridge, Solo, Interlude, Outro, Part
        std::string letter;            // Familie (gleiche Buchstaben = gleicher Teil)
        float conf = 0.5f;
    };

    namespace detail
    {
        constexpr int nRoles = 15;
        enum Role { rVox = 0, rBvox, rKick, rSnare, rToms, rHats, rCym, rDrum, rBass, rRgtr, rLead, rKeys, rSynth, rOrch, rFx };

        struct Bar
        {
            double E = -120; int act = 0; double dens = 0, riser = 0;
            std::array<double, 12> H {}, M {}; bool hasH = false, hasM = false;
            std::array<double, 8> R {};
            std::array<double, nRoles> I {};
            std::vector<uint32_t> lw;                    // Songtext: Wörter in diesem Takt (Kennzahl je Wort, in Reihenfolge)
        };

        inline double clampd (double v, double a, double b) { return std::max (a, std::min (b, v)); }

        template <size_t N>
        inline std::pair<std::array<double, N>, double> nvec (const std::array<double, N>& v)
        {
            std::array<double, N> o {}; double s = 0;
            for (size_t i = 0; i < N; ++i) { o[i] = v[i]; s += v[i] * v[i]; }
            s = std::sqrt (s);
            if (s > 0) for (auto& x : o) x /= s;
            return { o, s };
        }
        template <size_t N>
        inline double cosv (const std::array<double, N>& a, const std::array<double, N>& b, int shift)
        {
            double s = 0;
            for (size_t i = 0; i < N; ++i) s += a[i] * b[(i + (size_t) shift) % N];
            return s;
        }

        struct Seg
        {
            int first = 0, last = 0, len = 0, idx = -1, fam = -1;
            std::string kind, name, key, letter;
            bool unsure = false, lowConf = false, noMerge = false, fixed = false;
            double vox = 0, bvox = 0, lead = 0, drums = 0, kickbass = 0, riser = 0, e = 0, dens = 0, pos = 0, slope = 0, conf = 0.5;
        };

        // ---- MA.structure (KieseMusic-Regelwerk), Indizes wie im Original: Takte first..last
        inline std::vector<Seg> structure (const std::vector<Bar>& bars, bool audioOnly = false)
        {
            const int n = (int) bars.size();
            int first = -1, last = -1;
            for (int i = 0; i < n; ++i)
                if (bars[(size_t) i].act > 0 && bars[(size_t) i].E > -80) { if (first < 0) first = i; last = i; }
            if (first < 0 || last - first < 3) return {};

            // 1) Merkmale normalisieren
            double Emin = 1e9, Emax = -1e9, densMax = 1e-9;
            for (int i = first; i <= last; ++i) { Emin = std::min (Emin, bars[(size_t) i].E); Emax = std::max (Emax, bars[(size_t) i].E); densMax = std::max (densMax, bars[(size_t) i].dens); }
            const double Er = std::max (6.0, Emax - Emin);
            struct F_ { std::array<double, 12> H {}, M {}; double Hs = 0, Ms = 0; std::array<double, 8> R {}; std::array<double, nRoles> I {};
                        double e = 0, vox = 0, bvox = 0, lead = 0, drums = 0, kickbass = 0, riser = 0, dens = 0; };
            std::vector<F_> F ((size_t) n);
            for (int i = first; i <= last; ++i)
            {
                const auto& b = bars[(size_t) i];
                auto& f = F[(size_t) i];
                auto h = nvec (b.H); f.H = h.first; f.Hs = b.hasH ? h.second : 0.0;
                auto m = nvec (b.M); f.M = m.first; f.Ms = b.hasM ? m.second : 0.0;
                f.R = nvec (b.R).first;
                f.I = b.I;
                f.drums = std::max ({ b.I[rKick], b.I[rSnare], b.I[rHats], b.I[rCym], b.I[rDrum], b.I[rToms] });
                f.e = (b.E - Emin) / Er;
                f.vox = std::max (b.I[rVox], 0.5 * b.I[rBvox]); f.bvox = b.I[rBvox]; f.lead = b.I[rLead];
                f.kickbass = std::min (std::max (b.I[rKick], b.I[rDrum]), b.I[rBass]);
                f.riser = b.riser; f.dens = b.dens / densMax;
            }

            // 2) Ähnlichkeit zweier Takte
            auto barsim = [&] (int i, int j, int shift)
            {
                const auto& a = F[(size_t) i]; const auto& b = F[(size_t) j];
                double hsim = 0;
                if (a.Hs > 0 && b.Hs > 0) hsim = cosv (a.H, b.H, shift);
                else if (a.Hs == 0 && b.Hs == 0) hsim = 0.6;
                double wH = 0.35, wM = 0, wR = 0, wI = 0.4, wE = 0.1, msim = 0, rsim = 0;
                const bool va = a.vox > 0.3, vb = b.vox > 0.3;
                if (audioOnly) { wH = 0.6; wI = 0.25; wE = 0.15; }   // ein Signal: Harmonie trägt, Melodie zu unsicher
                else if (va && vb)
                {
                    wH = 0.3; wM = 0.25; wR = 0.12; wI = 0.25; wE = 0.08;
                    msim = (a.Ms > 0 && b.Ms > 0) ? cosv (a.M, b.M, shift) : 0.5;
                    rsim = cosv (a.R, b.R, 0);
                }
                double d = 0; for (int r = 0; r < nRoles; ++r) d += std::abs (a.I[(size_t) r] - b.I[(size_t) r]);
                const double isim = clampd (1 - (d / nRoles) * 3, 0, 1);
                const double esim = 1 - std::abs (a.e - b.e);
                double tot = (wH * hsim + wM * msim + wR * rsim + wI * isim + wE * esim) / (wH + wM + wR + wI + wE);
                if (va != vb) tot -= audioOnly ? 0.06 : 0.12;
                return tot;
            };
            std::vector<std::vector<double>> S ((size_t) n, std::vector<double> ((size_t) n, 0.0));
            for (int i = first; i <= last; ++i)
                for (int j = i; j <= last; ++j)
                    S[(size_t) i][(size_t) j] = S[(size_t) j][(size_t) i] = (i == j) ? 1.0 : barsim (i, j, 0);

            // 3) Grenzen
            auto mean_of = [&] (double F_::* field, int a1, int a2)
            {
                double s2 = 0; int c = 0;
                for (int x = std::max (first, a1); x <= std::min (last, a2); ++x) { s2 += F[(size_t) x].*field; ++c; }
                return c > 0 ? s2 / c : 0.0;
            };
            std::vector<double> Es;
            for (int i = first; i <= last; ++i) Es.push_back (bars[(size_t) i].E);
            std::sort (Es.begin(), Es.end());
            const double medE = Es[Es.size() / 2];
            int start = first;
            for (int i = first; i <= last; ++i) if (bars[(size_t) i].E > medE - 20) { start = i; break; }
            auto asim = [&] (int a, int b, int L)
            {
                double s2 = 0; int c = 0;
                for (int k = 0; k < L; ++k) if (a + k >= first && b + k <= last) { s2 += S[(size_t) (a + k)][(size_t) (b + k)]; ++c; }
                return c > 0 ? s2 / c : 1.0;
            };
            auto fchange = [&] (int i, int w)
            {
                return 0.6 * std::abs (mean_of (&F_::vox, i - w, i - 1) - mean_of (&F_::vox, i, i + w - 1))
                     + 0.5 * std::abs (mean_of (&F_::e, i - w, i - 1) - mean_of (&F_::e, i, i + w - 1))
                     + 0.4 * std::abs (mean_of (&F_::drums, i - w, i - 1) - mean_of (&F_::drums, i, i + w - 1));
            };
            std::map<int, int> repB;
            for (int L = 4; L <= last - first; ++L)
            {
                int run = 0;
                auto mark = [&] (int x) { if (x > first && x <= last) repB[x] += 1; };
                for (int i = first; i <= last - L + 1; ++i)
                {
                    const double v = (i + L <= last) ? S[(size_t) i][(size_t) (i + L)] : 0.0;
                    if (v >= 0.86) ++run;
                    else
                    {
                        if (run >= 4) { mark (i - run); mark (i); mark (i - run + L); mark (i + L); }
                        run = 0;
                    }
                }
            }
            // 2D-Präfixsummen (Index +1 versetzt)
            std::vector<std::vector<double>> P ((size_t) n + 1, std::vector<double> ((size_t) n + 1, 0.0));
            for (int i = first; i <= last; ++i)
                for (int j = first; j <= last; ++j)
                    P[(size_t) i + 1][(size_t) j + 1] = S[(size_t) i][(size_t) j] + P[(size_t) i][(size_t) j + 1] + P[(size_t) i + 1][(size_t) j] - P[(size_t) i][(size_t) j];
            auto bsum = [&] (int i1, int i2, int j1, int j2) -> std::pair<double, int>
            {
                i1 = std::max (first, i1); j1 = std::max (first, j1); i2 = std::min (last, i2); j2 = std::min (last, j2);
                if (i2 < i1 || j2 < j1) return { 0.0, 0 };
                return { P[(size_t) i2 + 1][(size_t) j2 + 1] - P[(size_t) i1][(size_t) j2 + 1] - P[(size_t) i2 + 1][(size_t) j1] + P[(size_t) i1][(size_t) j1], (i2 - i1 + 1) * (j2 - j1 + 1) };
            };
            auto foote = [&] (int i, int w)
            {
                auto a = bsum (i - w, i - 1, i - w, i - 1), b = bsum (i, i + w - 1, i, i + w - 1), c = bsum (i - w, i - 1, i, i + w - 1);
                if (a.second == 0 || b.second == 0 || c.second == 0) return 0.0;
                return std::max (0.0, 0.5 * (a.first / a.second + b.first / b.second) - c.first / c.second);
            };
            std::map<int, double> bnd;
            std::vector<double> bv;
            for (int i = start + 1; i <= last; ++i)
            {
                bnd[i] = 1.2 * foote (i, 4) + 0.6 * foote (i, 2) + 0.6 * foote (i, 8) + 0.6 * fchange (i, 2) + 0.02 * std::min (4, repB.count (i) ? repB[i] : 0);
                bv.push_back (bnd[i]);
            }
            std::sort (bv.begin(), bv.end());
            auto q = [&] (double p) { if (bv.empty()) return 0.0; const int k = std::clamp ((int) std::floor (bv.size() * p + 0.5), 1, (int) bv.size()); return bv[(size_t) k - 1]; };
            const double lambda = 0.5 * q (0.85) + 0.5 * q (0.7) + 0.02;
            std::vector<double> wv;
            for (int i = start; i <= last - 3; ++i) { auto w = bsum (i, i + 3, i, i + 3); wv.push_back (w.first / w.second); }
            std::sort (wv.begin(), wv.end());
            const double theta = (wv.empty() ? 0.9 : wv[(size_t) std::max (0, (int) std::floor (wv.size() * 0.5) - 1)]) - 0.04;
            auto lenBonus = [&] (int L)
            {
                if (L == 4 || L == 8 || L == 16) return 0.35 * lambda;
                if (L == 2 || L == 6 || L == 12) return 0.0;
                if (L == 1) return -10.0;
                return -0.25 * lambda;
            };
            auto homog = [&] (int q0, int p0)
            {
                auto w = bsum (q0, p0 - 1, q0, p0 - 1);
                if (w.second == 0) return 0.0;
                double pen = -6 * lambda * std::max (0.0, theta - w.first / w.second) * std::min (2.0, (p0 - q0) / 8.0);
                const int L = p0 - q0;
                if (L >= 8)
                {
                    double worst = 1;
                    for (int m = 4; m <= L - 4; m += 2)
                    {
                        auto c = bsum (q0, q0 + m - 1, q0 + m, p0 - 1);
                        auto a = bsum (q0, q0 + m - 1, q0, q0 + m - 1);
                        auto b = bsum (q0 + m, p0 - 1, q0 + m, p0 - 1);
                        if (c.second > 0) worst = std::min (worst, c.first / c.second - 0.5 * (a.first / a.second + b.first / b.second) + theta);
                    }
                    pen -= 5 * lambda * std::max (0.0, theta - 0.02 - worst);
                }
                return pen;
            };
            std::vector<double> best ((size_t) last + 2, -1e18);
            std::vector<int> from ((size_t) last + 2, -1);
            best[(size_t) start] = 0;
            for (int p0 = start + 1; p0 <= last + 1; ++p0)
                for (int q0 = std::max (start, p0 - 32); q0 <= p0 - 1; ++q0)
                    if (best[(size_t) q0] > -1e17)
                    {
                        const double v = best[(size_t) q0] + (q0 > start ? bnd[q0] : 0.0) + lenBonus (p0 - q0) + homog (q0, p0) - lambda;
                        if (v > best[(size_t) p0]) { best[(size_t) p0] = v; from[(size_t) p0] = q0; }
                    }
            std::vector<int> cuts;
            for (int p0 = last + 1; p0 > start && p0 >= 0; p0 = from[(size_t) p0]) cuts.push_back (p0);
            std::sort (cuts.begin(), cuts.end());
            std::vector<Seg> segs;
            int s0 = start;
            for (int c : cuts) if (c - 1 >= s0) { Seg sg; sg.first = s0; sg.last = c - 1; segs.push_back (sg); s0 = c; }
            if (segs.empty()) { Seg sg; sg.first = start; sg.last = last; segs.push_back (sg); }
            for (bool changed = true; changed;)
            {
                changed = false;
                for (size_t k = 0; k + 1 < segs.size(); ++k)
                {
                    auto& A1 = segs[k]; auto& B1 = segs[k + 1];
                    const int la = A1.last - A1.first + 1, lb = B1.last - B1.first + 1;
                    if ((la <= 4 || lb <= 4) && la + lb <= 16)
                    {
                        auto c = bsum (A1.first, A1.last, B1.first, B1.last);
                        if (c.second > 0 && c.first / c.second >= 0.9) { A1.last = B1.last; segs.erase (segs.begin() + (long) k + 1); changed = true; break; }
                    }
                }
            }
            first = start;

            // 4) Merkmale je Teil
            const int total = last - first + 1;
            for (size_t k = 0; k < segs.size(); ++k)
            {
                auto& sg = segs[k];
                sg.idx = (int) k;
                sg.len = sg.last - sg.first + 1;
                sg.vox = mean_of (&F_::vox, sg.first, sg.last); sg.bvox = mean_of (&F_::bvox, sg.first, sg.last);
                sg.lead = mean_of (&F_::lead, sg.first, sg.last); sg.drums = mean_of (&F_::drums, sg.first, sg.last);
                sg.kickbass = mean_of (&F_::kickbass, sg.first, sg.last); sg.riser = mean_of (&F_::riser, sg.first, sg.last);
                sg.e = mean_of (&F_::e, sg.first, sg.last); sg.dens = mean_of (&F_::dens, sg.first, sg.last);
                sg.pos = ((sg.first + sg.last) / 2.0 - first) / total;
            }

            // 5) Wiederholungen -> Familien
            auto segsim = [&] (const Seg& A, const Seg& B)
            {
                const int la = A.len, lb = B.len, L = std::min (la, lb);
                double bestV = 0;
                for (int off = 0; off <= std::abs (la - lb); off += 2)
                {
                    double s = 0;
                    for (int k = 0; k < L; ++k) s += S[(size_t) (A.first + (la > lb ? off : 0) + k)][(size_t) (B.first + (lb > la ? off : 0) + k)];
                    bestV = std::max (bestV, s / L);
                    for (int sh = 1; sh <= 11; ++sh)
                    {
                        double t = 0;
                        for (int k = 0; k < L; ++k) t += barsim (A.first + (la > lb ? off : 0) + k, B.first + (lb > la ? off : 0) + k, sh);
                        bestV = std::max (bestV, 0.95 * t / L);
                    }
                }
                return bestV * (0.85 + 0.15 * L / std::max (la, lb));
            };
            const int nS = (int) segs.size();
            // Songtext: Wortpaare je Teil. Gleicher Text = fast sicher derselbe Teil (der Refrain wiederholt seinen Text,
            // Strophen haben gleiche Musik, aber neuen Text). Erkennungsfehler stören wenig: es zählt der Anteil gemeinsamer Paare.
            std::vector<std::vector<uint64_t>> LB ((size_t) nS);
            for (int a = 0; a < nS; ++a)
            {
                std::vector<uint32_t> w; for (int i = segs[(size_t) a].first; i <= segs[(size_t) a].last; ++i) w.insert (w.end(), bars[(size_t) i].lw.begin(), bars[(size_t) i].lw.end());
                auto& v = LB[(size_t) a]; for (size_t k = 0; k + 1 < w.size(); ++k) v.push_back (((uint64_t) w[k] << 32) | w[k + 1]);
                std::sort (v.begin(), v.end()); v.erase (std::unique (v.begin(), v.end()), v.end());
            }
            auto lsim = [&] (int a, int b) -> double     // -1 = zu wenig Text zum Vergleichen
            {
                const auto& A = LB[(size_t) a]; const auto& B = LB[(size_t) b];
                if (A.size() < 3 || B.size() < 3) return -1.0;
                size_t i = 0, j = 0, c = 0; while (i < A.size() && j < B.size()) { if (A[i] == B[j]) { ++c; ++i; ++j; } else if (A[i] < B[j]) ++i; else ++j; }
                return (double) c / (double) std::min (A.size(), B.size());
            };
            std::vector<std::vector<double>> LS ((size_t) nS, std::vector<double> ((size_t) nS, -1.0));
            for (int a = 0; a < nS; ++a) for (int b = a + 1; b < nS; ++b) LS[(size_t) a][(size_t) b] = LS[(size_t) b][(size_t) a] = lsim (a, b);
            std::vector<std::vector<double>> SS ((size_t) nS, std::vector<double> ((size_t) nS, 1.0));
            std::vector<double> all;
            for (int a = 0; a < nS; ++a)
                for (int b = a + 1; b < nS; ++b)
                {
                    double v = segsim (segs[(size_t) a], segs[(size_t) b]);
                    const double l = LS[(size_t) a][(size_t) b];
                    if (l >= 0.45 && v >= 0.5) v = std::max (v, std::min (0.98, v + 0.35 * l));      // gleicher Text hebt die Ähnlichkeit an
                    SS[(size_t) a][(size_t) b] = SS[(size_t) b][(size_t) a] = v; all.push_back (v);
                }
            double m2 = 0, s2 = 0;
            for (double v : all) m2 += v;
            m2 /= std::max<size_t> (1, all.size());
            for (double v : all) s2 += (v - m2) * (v - m2);
            s2 = std::sqrt (s2 / std::max<size_t> (1, all.size()));
            double tau = clampd (m2 + 0.7 * s2, 0.72, 0.9);
            {
                std::vector<double> sv;
                for (double v : all) if (v >= 0.6) sv.push_back (std::min (1.0, v));
                std::sort (sv.begin(), sv.end());
                double bestGap = 0.04, gapTau = -1;
                for (size_t k = 0; k + 1 < sv.size(); ++k)
                    if (sv[k + 1] >= 0.8 && sv[k] <= 0.93 && sv[k + 1] - sv[k] > bestGap) { bestGap = sv[k + 1] - sv[k]; gapTau = (sv[k] + sv[k + 1]) / 2; }
                for (int k = (int) sv.size() - 2; k >= 0; --k)
                    if (sv[(size_t) k + 1] >= 0.85 && sv[(size_t) k] <= 0.95 && sv[(size_t) k + 1] - sv[(size_t) k] > 0.06) { gapTau = (sv[(size_t) k] + sv[(size_t) k + 1]) / 2; break; }
                tau = gapTau > 0 ? clampd (gapTau, audioOnly ? 0.78 : 0.84, 0.93) : std::max (tau, audioOnly ? 0.80 : 0.84);
            }
            if (std::getenv ("KM_DEBUG_STRUCT"))
            {
                std::fprintf (stderr, "tau %.3f  segs %d  start %d\n", tau, nS, first);
                for (int a = 0; a < nS; ++a) { std::fprintf (stderr, "%3d-%3d e%.2f v%.2f |", segs[(size_t) a].first, segs[(size_t) a].last, segs[(size_t) a].e, segs[(size_t) a].vox); for (int b = 0; b < nS; ++b) std::fprintf (stderr, " %.2f", SS[(size_t) a][(size_t) b]); std::fprintf (stderr, "\n"); }
            }
            struct Fam { std::vector<int> segs; int n = 0; double vox = 0, e = 0, bvox = 0, pos = 0, stab = 0; std::string letter; };
            std::vector<Fam> fams;
            for (int a = 0; a < nS; ++a)
            {
                auto& sg = segs[(size_t) a];
                int bestF = -1; double bestV = 0;
                for (size_t fi = 0; fi < fams.size(); ++fi)
                    for (int mb : fams[fi].segs)
                    {
                        const auto& o = segs[(size_t) mb];
                        const double v = SS[(size_t) a][(size_t) o.idx] - 2.5 * std::max (0.0, std::abs (sg.e - o.e) - 0.05) - 0.8 * std::max (0.0, std::abs (sg.vox - o.vox) - 0.3);
                        if (v > bestV) { bestV = v; bestF = (int) fi; }
                    }
                if (bestF >= 0 && bestV >= tau) { fams[(size_t) bestF].segs.push_back (a); sg.fam = bestF; }
                else { Fam f; f.segs.push_back (a); fams.push_back (f); sg.fam = (int) fams.size() - 1; }
            }
            // Songtext trennt, was die Musik nicht trennt: gleiche Akkorde, aber ein Teil wiederholt seinen Text (Refrain),
            // der andere nicht (Strophen) -> zwei Familien
            {
                const size_t nf = fams.size();
                for (size_t fi = 0; fi < nf; ++fi)
                {
                    auto& fam = fams[fi];
                    if (fam.segs.size() < 3) continue;
                    std::vector<int> rep, other; int known = 0;
                    for (int a : fam.segs)
                    {
                        double mx = -1.0; for (int b : fam.segs) if (b != a) mx = std::max (mx, LS[(size_t) a][(size_t) b]);
                        if (mx >= 0.0) ++known;
                        if (mx >= 0.5) rep.push_back (a); else if (mx >= 0.0 && mx < 0.2) other.push_back (a);
                    }
                    if (rep.size() >= 2 && ! other.empty() && known >= 3)
                    {
                        Fam nfam; nfam.segs = rep;
                        std::vector<int> keep; for (int a : fam.segs) if (std::find (rep.begin(), rep.end(), a) == rep.end()) keep.push_back (a);
                        fam.segs = keep;
                        fams.push_back (nfam);
                        for (int a : fams.back().segs) segs[(size_t) a].fam = (int) fams.size() - 1;
                    }
                }
            }
            // Text-Wiederholung je Familie (Mittel der Paare mit genug Text, -1 = unbekannt)
            auto famLyr = [&] (int fi) -> double
            {
                if (fi < 0 || fi >= (int) fams.size()) return -1.0;
                double t = 0; int c = 0; const auto& f = fams[(size_t) fi].segs;
                for (size_t x = 0; x < f.size(); ++x) for (size_t y = x + 1; y < f.size(); ++y) { const double l = LS[(size_t) segs[(size_t) f[x]].idx][(size_t) segs[(size_t) f[y]].idx]; if (l >= 0) { t += l; ++c; } }
                return c > 0 ? t / c : -1.0;
            };
            auto famStats = [&] ()
            {
                for (size_t fi = 0; fi < fams.size(); ++fi)
                {
                    auto& fam = fams[fi];
                    const int n2 = (int) fam.segs.size();
                    fam.n = n2;
                    if (n2 == 0) continue;
                    double v = 0, e = 0, bvx = 0, pos = 0;
                    for (int si : fam.segs) { v += segs[(size_t) si].vox; e += segs[(size_t) si].e; bvx += segs[(size_t) si].bvox; pos += segs[(size_t) si].pos; }
                    fam.vox = v / n2; fam.e = e / n2; fam.bvox = bvx / n2; fam.pos = pos / n2;
                    double st = 0; int c = 0;
                    for (int x = 0; x < n2; ++x) for (int y = x + 1; y < n2; ++y) { st += SS[(size_t) segs[(size_t) fam.segs[(size_t) x]].idx][(size_t) segs[(size_t) fam.segs[(size_t) y]].idx]; ++c; }
                    fam.stab = c > 0 ? st / c : 0;
                    fam.letter = std::string (1, (char) ('A' + std::min<size_t> (25, fi)));
                    for (int si : fam.segs) segs[(size_t) si].letter = fam.letter;
                }
            };
            famStats();

            // 6) Funktion bestimmen
            const double VOC = 0.3;
            std::vector<int> vocalFams;
            for (size_t fi = 0; fi < fams.size(); ++fi) if (fams[fi].vox >= 0.35) vocalFams.push_back ((int) fi);
            double eMin = 1e9, eMax = -1e9;
            for (int fi : vocalFams) { eMin = std::min (eMin, fams[(size_t) fi].e); eMax = std::max (eMax, fams[(size_t) fi].e); }
            auto eRank = [&] (const Fam& f) { return eMax - eMin < 0.05 ? 0.5 : (f.e - eMin) / (eMax - eMin); };
            auto isSolo = [&] (const Seg& sg) { return sg.vox < 0.25 && sg.lead >= 0.4; };

            int chorusF = -1, patVerse = -1; double chorusScore = -1, second = -1;
            {
                std::map<std::pair<int, int>, int> cnt, viaPre;
                auto voc = [&] (const Seg* sg) { return sg != nullptr && sg->vox >= VOC; };
                for (int i = 0; i + 1 < nS; ++i)
                {
                    const Seg* a = &segs[(size_t) i]; const Seg* b = &segs[(size_t) i + 1];
                    if (voc (a) && voc (b) && a->fam != b->fam) cnt[{ a->fam, b->fam }] += 1;
                    const Seg* c = i + 2 < nS ? &segs[(size_t) i + 2] : nullptr;
                    if (c && voc (a) && voc (c) && a->fam != c->fam && b->fam != a->fam && b->fam != c->fam && b->len <= 8)
                    { cnt[{ a->fam, c->fam }] += 1; viaPre[{ a->fam, c->fam }] += 1; }
                }
                double bs = 0; int bA = -1, bB = -1;
                for (auto& kv : cnt)
                {
                    const int fa = kv.first.first, fb = kv.first.second, nn = kv.second;
                    const auto& A1 = fams[(size_t) fa]; const auto& B1 = fams[(size_t) fb];
                    if (nn >= 2 && B1.e >= A1.e - 0.03)
                    {
                        int leads = 0, occ = 0; double blen = 0;
                        for (int i2 = 0; i2 < nS; ++i2)
                            if (segs[(size_t) i2].fam == fb)
                            {
                                ++occ; blen += segs[(size_t) i2].len;
                                if (i2 + 1 < nS)
                                {
                                    const auto& nx = segs[(size_t) i2 + 1];
                                    if (nx.vox >= VOC && nx.fam != fb && nx.fam != fa && fams[(size_t) nx.fam].e >= B1.e - 0.03) ++leads;
                                }
                            }
                        blen = occ > 0 ? blen / occ : 0;
                        const double sc = nn + 2 * (B1.e - A1.e) + 0.5 * std::min (1.0, B1.bvox * 1.5) + 0.3 * B1.stab
                                        + 0.6 * (viaPre.count (kv.first) ? viaPre[kv.first] : 0) + 0.5 * std::min (1.0, blen / 8) - 1.5 * (occ > 0 ? (double) leads / occ : 0.0)
                                        + 2.0 * std::max (0.0, famLyr (fb)) - 1.5 * std::max (0.0, famLyr (fa) - 0.4);     // Refrain wiederholt seinen Text
                        if (sc > bs) { bs = sc; bA = fa; bB = fb; }
                    }
                }
                if (bB >= 0) { chorusF = bB; patVerse = bA; chorusScore = 0.9; second = 0.5; }
            }
            if (chorusF < 0)
                for (int fi : vocalFams)
                {
                    const auto& fam = fams[(size_t) fi];
                    const double occ = std::min (fam.n, 4) / 4.0;
                    const double sc = 0.34 * occ + 0.26 * eRank (fam) + 0.18 * std::min (1.0, fam.bvox * 1.5) + 0.08 * fam.pos + 0.14 * (fam.n >= 2 ? fam.stab : 0.0)
                                    + 0.35 * std::max (0.0, famLyr (fi));
                    if (sc > chorusScore) { second = chorusScore; chorusScore = sc; chorusF = fi; }
                    else if (sc > second) second = sc;
                }
            // Text-Gegenprobe: wiederholt eine andere Gesangs-Familie ihren Text deutlich, die gewählte aber nicht, ist jene der Refrain
            {
                int lyrF = -1; double lyrBest = 0.6;
                for (int fi : vocalFams) if (fams[(size_t) fi].n >= 2) { const double l = famLyr (fi); if (l > lyrBest) { lyrBest = l; lyrF = fi; } }
                const double cl = famLyr (chorusF);
                if (lyrF >= 0 && lyrF != chorusF && cl >= 0.0 && cl < 0.25) { if (chorusF >= 0) patVerse = chorusF; chorusF = lyrF; }
            }
            if (chorusF >= 0)
            {
                for (size_t fi = 0; fi < fams.size(); ++fi)
                {
                    auto& fam = fams[fi];
                    if ((int) fi != chorusF && fam.vox >= 0.35 && ! fam.segs.empty())
                    {
                        double b = 0;
                        for (int a1 : fam.segs) for (int b1 : fams[(size_t) chorusF].segs) b = std::max (b, SS[(size_t) segs[(size_t) a1].idx][(size_t) segs[(size_t) b1].idx]);
                        const bool bvOk = ! (fams[(size_t) chorusF].bvox >= 0.3 && fam.bvox < 0.15);
                        if (b >= tau - 0.06 && fam.e >= fams[(size_t) chorusF].e - 0.08 && bvOk)
                        {
                            for (int si : fam.segs) { segs[(size_t) si].fam = chorusF; fams[(size_t) chorusF].segs.push_back (si); }
                            fam.segs.clear(); fam.n = 0;
                        }
                    }
                }
            }
            for (auto& sg : segs) if (sg.fam == chorusF) sg.kind = sg.vox >= VOC ? "Chorus" : "ChorusInst";
            // doppelte Refrains auseinandernehmen
            {
                std::vector<int> cl;
                for (auto& sg : segs) if (sg.kind == "Chorus") cl.push_back (sg.len);
                std::sort (cl.begin(), cl.end());
                const int Lc = cl.empty() ? 8 : cl[(size_t) std::max (0, (int) std::ceil (cl.size() / 2.0) - 1)];
                if (Lc >= 6)
                {
                    std::vector<Seg> out;
                    for (auto& sg : segs)
                    {
                        if (sg.kind == "Chorus" && sg.len >= 2 * Lc - 1 && asim (sg.first, sg.first + Lc, Lc) >= tau - 0.05)
                        {
                            for (int k = 0; sg.first + k * Lc <= sg.last; ++k)
                            {
                                Seg p = sg;
                                p.first = sg.first + k * Lc;
                                p.last = (sg.first + (k + 1) * Lc - 1 <= sg.last && sg.last - (sg.first + (k + 1) * Lc - 1) >= 2) ? sg.first + (k + 1) * Lc - 1 : sg.last;
                                p.len = p.last - p.first + 1; p.noMerge = true;
                                out.push_back (p);
                                if (p.last == sg.last) break;
                            }
                        }
                        else out.push_back (sg);
                    }
                    segs = out;
                }
            }
            const int N2 = (int) segs.size();
            auto similar = [&] (const Seg& a1, const Seg& b1) { return (a1.idx >= 0 && b1.idx >= 0) ? SS[(size_t) a1.idx][(size_t) b1.idx] : 0.0; };
            auto famN = [&] (int fi) { return fi >= 0 && fi < (int) fams.size() ? (int) fams[(size_t) fi].segs.size() : 0; };
            std::vector<int> chIdx;
            for (int i = 0; i < N2; ++i) if (segs[(size_t) i].kind == "Chorus") chIdx.push_back (i);
            struct PC { int i, fam; };
            std::vector<PC> preCand;
            for (int ci : chIdx)
            {
                if (ci - 1 < 0) continue;
                auto& p = segs[(size_t) ci - 1];
                if (p.kind.empty() && p.vox >= VOC && ci - 2 >= 0)
                {
                    auto& qq = segs[(size_t) ci - 2];
                    if (qq.kind.empty() && qq.vox >= VOC && similar (p, qq) < tau && p.len <= 8) preCand.push_back ({ ci - 1, p.fam });
                }
            }
            std::map<int, int> famCount;
            for (auto& pc : preCand) famCount[pc.fam] += 1;
            for (auto& pc : preCand)
            {
                if (famCount[pc.fam] >= 2) segs[(size_t) pc.i].kind = "Pre-Chorus";
                else if (chIdx.size() < 2) { segs[(size_t) pc.i].kind = "Pre-Chorus"; segs[(size_t) pc.i].unsure = true; }
            }
            std::map<int, bool> verseFam;
            std::vector<int> verseSegs;
            if (patVerse >= 0)
            {
                verseFam[patVerse] = true;
                for (int i = 0; i < N2; ++i) { auto& sg = segs[(size_t) i]; if (sg.fam == patVerse && sg.kind.empty() && sg.vox >= VOC) { sg.kind = "Verse"; verseSegs.push_back (i); } }
            }
            auto verse_like = [&] (const Seg& sg)
            {
                if (verseFam.count (sg.fam)) return true;
                for (int v : verseSegs) if (similar (sg, segs[(size_t) v]) >= tau - 0.08) return true;
                return false;
            };
            for (size_t nn = 0; nn < chIdx.size(); ++nn)
            {
                int k = chIdx[nn] - 1;
                if (k >= 0 && segs[(size_t) k].kind == "Pre-Chorus") --k;
                while (k >= 0 && segs[(size_t) k].kind.empty() && segs[(size_t) k].vox >= VOC)
                {
                    if (nn + 1 >= 3 && ! verseSegs.empty() && ! verse_like (segs[(size_t) k])) break;
                    segs[(size_t) k].kind = "Verse"; verseFam[segs[(size_t) k].fam] = true; verseSegs.push_back (k);
                    --k;
                }
            }
            for (auto& sg : segs) if (sg.kind.empty() && sg.vox >= VOC && verseFam.count (sg.fam)) sg.kind = "Verse";
            auto isMain = [] (const std::string& k) { return k == "Verse" || k == "Chorus" || k == "Pre-Chorus"; };
            for (int i = 1; i < N2; ++i)
            {
                auto& sg = segs[(size_t) i];
                if (sg.kind.empty() && segs[(size_t) i - 1].kind == "Chorus" && famN (sg.fam) >= 2 && sg.len <= 8)
                {
                    bool allAfter = true;
                    for (int j2 = 0; j2 < N2; ++j2) if (segs[(size_t) j2].fam == sg.fam && (j2 == 0 || segs[(size_t) j2 - 1].kind != "Chorus")) allAfter = false;
                    if (allAfter) for (auto& o : segs) if (o.fam == sg.fam) o.kind = "Post-Chorus";
                }
            }
            int firstMain = -1, lastChorus = -1;
            for (int i = 0; i < N2; ++i) { if (isMain (segs[(size_t) i].kind) && firstMain < 0) firstMain = i; if (segs[(size_t) i].kind == "Chorus") lastChorus = i; }
            std::map<int, bool> introFam;
            if (firstMain >= 0)
                for (int i = 0; i < firstMain; ++i) { if (! segs[(size_t) i].fixed) segs[(size_t) i].kind = "Intro"; introFam[segs[(size_t) i].fam] = true; }
            if (lastChorus >= 0)
            {
                int i = lastChorus + 1;
                while (i < N2 && segs[(size_t) i].kind == "Post-Chorus") ++i;
                for (int k = i; k < N2; ++k) if (! segs[(size_t) k].fixed) segs[(size_t) k].kind = "Outro";
            }
            int chorusesBefore = 0, bridgeFam = -1;
            std::map<int, bool> seenFam;
            auto intro_like = [&] (const Seg& sg)
            {
                if (introFam.count (sg.fam)) return true;
                for (auto& o : segs) if (o.kind == "Intro" && &o != &sg && similar (sg, o) >= tau - 0.08) return true;
                return false;
            };
            for (int i = 0; i < N2; ++i)
            {
                auto& sg = segs[(size_t) i];
                if (sg.kind == "Chorus") ++chorusesBefore;
                if ((sg.kind.empty() || sg.kind == "ChorusInst") && isSolo (sg)) sg.kind = "Solo";
                if (sg.kind.empty() || sg.kind == "ChorusInst")
                {
                    const bool isNew = ! seenFam.count (sg.fam);
                    const Seg* pv = i > 0 ? &segs[(size_t) i - 1] : nullptr;
                    const Seg* nx = i + 1 < N2 ? &segs[(size_t) i + 1] : nullptr;
                    if (sg.kind != "ChorusInst" && chorusesBefore >= 2 && isNew && (bridgeFam < 0 || bridgeFam == sg.fam)
                        && pv && (pv->kind == "Chorus" || pv->kind == "Post-Chorus" || pv->fam == bridgeFam))
                    { sg.kind = "Bridge"; bridgeFam = sg.fam; }
                    else if (sg.kind != "ChorusInst" && bridgeFam == sg.fam) sg.kind = "Bridge";
                    else if (sg.vox < VOC && (intro_like (sg) || (pv && pv->kind == "Chorus" && nx && nx->kind == "Verse"))) sg.kind = "Interlude";
                    else { sg.kind = "Part"; sg.lowConf = true; sg.unsure = true; }
                }
                if (sg.kind == "Solo" && (i == 0 || i == N2 - 1)) sg.kind = i == 0 ? "Intro" : "Outro";
                seenFam[sg.fam] = true;
            }
            if (vocalFams.empty())
                for (auto& sg : segs)
                    if (! sg.fixed && sg.kind != "Intro" && sg.kind != "Outro" && sg.kind != "Solo") { sg.kind = "Part"; sg.lowConf = true; }

            // 7) gleichartige Nachbarn zusammenführen
            std::vector<Seg> merged;
            for (auto& sg : segs)
            {
                if (! merged.empty())
                {
                    auto& pv = merged.back();
                    if (pv.kind == sg.kind && ! (sg.noMerge || pv.noMerge) && pv.unsure == sg.unsure && (sg.kind != "Part" || pv.fam == sg.fam))
                    { pv.last = sg.last; pv.len = pv.last - pv.first + 1; continue; }
                }
                merged.push_back (sg);
            }
            segs = merged;

            // 8) Benennen und nummerieren
            std::map<std::string, int> count, seen;
            for (auto& sg : segs)
            {
                sg.key = sg.kind == "Part" ? "Part " + (sg.fam >= 0 && sg.fam < (int) fams.size() ? fams[(size_t) sg.fam].letter : std::string ("X")) : sg.kind;
                if (! sg.unsure) count[sg.key] += 1;
            }
            for (auto& sg : segs)
            {
                if (sg.unsure) sg.name = "";
                else if (count[sg.key] > 1 && sg.key != "Intro" && sg.key != "Outro" && sg.key.rfind ("Part ", 0) != 0)
                    sg.name = sg.key + " " + std::to_string (++seen[sg.key]);
                else sg.name = sg.key;
                sg.conf = sg.lowConf ? 0.4 : ((sg.kind == "Chorus" || sg.kind == "Verse") ? clampd (0.55 + (chorusScore - std::max (0.0, second)), 0.5, 0.95) : 0.65);
            }
            return segs;
        }
    }

    // Aus den Merkmalen der Akkord-Analyse: Takte bilden, Merkmale je Takt, Struktur bestimmen.
    // fullMix = false (saubere Akkord-Spur): kein Gesang -> neutrale Teilnamen (Part A, B …), wie im Regelwerk.
    // Wort mit Zeit (Sekunden der Aufnahme) – Songtext aus der Texterkennung, optional
    struct TimedWord { double t = 0; std::string text; };
    inline uint32_t wordKey (const std::string& w)
    {
        std::string n; for (unsigned char c : w) { if (c >= 0x80) n += (char) c; else if (std::isalnum (c)) n += (char) std::tolower (c); }
        if (n.empty()) return 0;
        uint32_t h = 2166136261u; for (unsigned char c : n) { h ^= c; h *= 16777619u; } return h == 0 ? 1 : h;
    }
    inline std::vector<Part> analyze (const km::chords::full::Result& res, bool fullMix, const std::vector<TimedWord>* lyrics = nullptr)
    {
        using namespace detail;
        std::vector<Part> out;
        const auto& beats = res.beats;
        const long long frames = (long long) res.feat.size();
        if (beats.size() < 16 || frames < 1000) return out;
        const int nb = (int) beats.size();
        auto fr = [&] (double t) { return std::clamp ((long long) std::llround (t), 0LL, frames - 1); };

        // Schlag-Merkmale
        std::vector<double> bE ((size_t) nb, 0), bLow ((size_t) nb, 0), bChg ((size_t) nb, 0);
        for (int k = 0; k < nb; ++k)
        {
            const long long a = fr (beats[(size_t) k]), b = k + 1 < nb ? fr (beats[(size_t) k + 1]) : std::min (frames - 1, a + 50);
            double e = 0; int c = 0;
            for (long long f = a; f < std::max (a + 1, b); ++f) { e += std::pow (10.0, res.feat[(size_t) f].eDb / 10.0); ++c; }
            bE[(size_t) k] = c > 0 ? e / c : 0;
            double lo = 0; for (long long f = std::max (0LL, a - 3); f <= std::min (frames - 1, a + 3); ++f) lo = std::max (lo, (double) res.feat[(size_t) f].lowOn);
            bLow[(size_t) k] = lo;
            const long long pa = std::max (0LL, a - 5), pb = std::min (frames - 1, a + 5);
            bChg[(size_t) k] = (res.chord[(size_t) pa] != res.chord[(size_t) pb] && res.chord[(size_t) pb] >= 0) ? 1.0 : 0.0;
        }
        double lowMax = 1e-9; for (double v : bLow) lowMax = std::max (lowMax, v);
        // Wo ist die "1"? Akkordwechsel + tiefe Einsätze (Kick) + Energiewechsel fallen auf die 1
        int phase = 0; double bestS = -1e18;
        for (int m = 0; m < 4; ++m)
        {
            double s = 0;
            for (int k = m; k < nb; k += 4)
            {
                s += 1.0 * bChg[(size_t) k] + 0.5 * bLow[(size_t) k] / lowMax;
                if (k >= 4 && k + 4 <= nb)
                {
                    double e1 = 0, e2 = 0; for (int qq = 1; qq <= 4; ++qq) { e1 += bE[(size_t) k - qq]; e2 += bE[(size_t) k + qq - 1]; }
                    const double v = std::abs (e2 - e1) / std::max (1e-12, e1 + e2);
                    s += 3.0 * v * v;
                }
            }
            if (s > bestS) { bestS = s; phase = m; }
        }
        // Takte
        std::vector<double> barStart;
        if (phase > 0) barStart.push_back (std::max (0.0, beats[(size_t) phase] - 4 * (beats[(size_t) phase] - beats[(size_t) phase - 1])));
        for (int k = phase; k < nb; k += 4) barStart.push_back (beats[(size_t) k]);
        barStart.push_back ((double) frames);
        const int nBars = (int) barStart.size() - 1;
        if (nBars < 8) return out;

        double bassMax = 1e-9, percMean = 0;
        for (auto& f : res.feat) { bassMax = std::max (bassMax, (double) f.bassE); percMean += f.perc; }
        percMean /= std::max<long long> (1, frames);
        std::vector<Bar> bars ((size_t) nBars);
        std::vector<double> barVoc;
        std::vector<std::array<double, 8>> barBand ((size_t) nBars);
        for (int i = 0; i < nBars; ++i)
        {
            auto& B = bars[(size_t) i];
            const long long a = fr (barStart[(size_t) i]), b = std::max (a + 1, fr (barStart[(size_t) i + 1]));
            double e = 0, perc = 0, bass = 0, vox = 0, low = 0; int c = 0, ons = 0; int lastPc = -1;
            for (long long f = a; f < b; ++f)
            {
                const auto& ff = res.feat[(size_t) f];
                e += std::pow (10.0, ff.eDb / 10.0); perc += ff.perc; bass += ff.bassE; low += ff.lowOn; ++c;
                double ts = 0; for (int k = 0; k < 12; ++k) ts += ff.tre[(size_t) k];
                if (ts > 1e-9) for (int k = 0; k < 12; ++k) B.H[(size_t) k] += 0.5 * ff.tre[(size_t) k] / ts;
                const int ch = res.chord[(size_t) f];
                if (ch >= 0) { const int r = ch / 2; B.H[(size_t) r] += 0.2; B.H[(size_t) ((r + ((ch & 1) ? 3 : 4)) % 12)] += 0.17; B.H[(size_t) ((r + 7) % 12)] += 0.13; }
                const bool sing = fullMix && ff.melPc >= 0 && ff.melDom > 0.5f;
                if (sing)
                {
                    vox += 1; B.M[(size_t) ff.melPc] += 1;
                    if (ff.melPc != lastPc) { const int slot = std::clamp ((int) (8.0 * (f - a) / (b - a)), 0, 7); B.R[(size_t) slot] += 1; }
                }
                lastPc = sing ? ff.melPc : -1;
                if (f > a && f + 1 < b && ff.onset > res.feat[(size_t) f - 1].onset && ff.onset >= res.feat[(size_t) f + 1].onset && ff.onset > 2.0f) ++ons;
            }
            c = std::max (c, 1);
            B.E = 10.0 * std::log10 (e / c + 1e-12);
            B.act = B.E > -70 ? 1 : 0;
            double hs = 0; for (double v : B.H) hs += v; B.hasH = hs > 1e-6;
            double ms = 0; for (double v : B.M) ms += v; B.hasM = ms > 0;
            B.dens = ons;
            (void) vox;
            double vs = 0; for (long long f = a; f < b; ++f) vs += res.feat[(size_t) f].vocal;
            barVoc.push_back (vs / c);
            const double pb = perc / c;
            B.I[rDrum] = std::clamp ((pb - 0.12) / 0.35, 0.0, 1.0);
            B.I[rKick] = std::clamp (low / c / std::max (1e-9, lowMax) * 4.0, 0.0, 1.0) * (B.I[rDrum] > 0.1 ? 1.0 : 0.3);
            B.I[rBass] = std::clamp (bass / c / bassMax * 2.0, 0.0, 1.0);
            B.I[rKeys] = 0.0;
            for (int k = 0; k < 8; ++k) { double be = 0; for (long long f = a; f < b; ++f) be += res.feat[(size_t) f].band[(size_t) k]; barBand[(size_t) i][(size_t) k] = 10.0 * std::log10 (be / c + 1e-12); }
        }
        // Klangfarbe/Besetzung: Bandenergie relativ zum lautesten Teil des Songs (0..1) in die Instrumenten-Rollen,
        // damit Besetzungswechsel (Strophe dünn, Refrain voll) in die Ähnlichkeit eingehen
        {
            const int slot[8] = { rBass, rRgtr, rKeys, rSynth, rLead, rOrch, rHats, rCym };
            for (int k = 0; k < 8; ++k)
            {
                std::vector<double> v; for (int i = 0; i < nBars; ++i) v.push_back (barBand[(size_t) i][(size_t) k]);
                std::sort (v.begin(), v.end());
                const double hi = v[(size_t) (0.95 * (v.size() - 1))];
                for (int i = 0; i < nBars; ++i)
                {
                    const double x = std::clamp (1.0 + (barBand[(size_t) i][(size_t) k] - hi) / 15.0, 0.0, 1.0);   // 15 dB unter dem Maximum = 0
                    if (slot[k] == rBass) bars[(size_t) i].I[rBass] = 0.5 * (bars[(size_t) i].I[rBass] + x);
                    else bars[(size_t) i].I[(size_t) slot[k]] = x;
                }
            }
        }
        // Gesang relativ zum Song: leiseste Takte (Intro, Pausen) = kein Gesang, typischer Songtakt = Gesang
        if (fullMix && ! barVoc.empty())
        {
            std::vector<double> sv = barVoc; std::sort (sv.begin(), sv.end());
            const double lo = sv[(size_t) (0.1 * (sv.size() - 1))], hi = sv[(size_t) (0.6 * (sv.size() - 1))];
            for (int i = 0; i < nBars; ++i) bars[(size_t) i].I[rVox] = hi - lo > 1e-6 ? std::clamp ((barVoc[(size_t) i] - lo) / (hi - lo), 0.0, 1.0) : 0.0;
        }
        // Songtext in die Takte: Wörter je Takt; mit erkanntem Text ist auch klar, wo gesungen wird
        if (lyrics != nullptr && lyrics->size() >= 12)
        {
            for (auto& w : *lyrics)
            {
                const double f = w.t * 100.0;                                   // Bilder (10 ms)
                const auto it = std::upper_bound (barStart.begin(), barStart.end(), f);
                const int bi = (int) (it - barStart.begin()) - 1;
                if (bi < 0 || bi >= nBars) continue;
                if (const uint32_t k = wordKey (w.text)) bars[(size_t) bi].lw.push_back (k);
            }
            for (auto& B : bars) if (B.lw.size() >= 3) B.I[rVox] = std::max (B.I[rVox], 0.6);
        }
        const auto segs = structure (bars, true);
        for (auto& sg : segs)
        {
            Part p;
            p.start = barStart[(size_t) sg.first];
            p.end = barStart[(size_t) std::min (sg.last + 1, nBars)];
            p.name = sg.name; p.kind = sg.kind == "ChorusInst" ? "Chorus" : sg.kind; p.letter = sg.letter; p.conf = (float) sg.conf;
            out.push_back (p);
        }
        return out;
    }
}
