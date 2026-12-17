#pragma once
#include <JuceHeader.h>
#include "FxDsp.h"

//==============================================================================
// 1.1.75 : routage libre du multi-effet (vue PATCH).
// Modules : les pedales (0..kIds-1), le Biband (kBB) et OUT (kOUT). Les sources
// (0 osc1, 1 osc2, 2 sub, 3 noise, 4 F1, 5 F2) envoient leur cable "sortie" vers
// un module (srcDest). Les modules se relient par des cables (edges).
// Prises : pedale et Biband 1 entree / 1 sortie ; Splitter 3 entrees (0 IN,
// 1 retour A, 2 retour B) et 3 sorties (0 OUT, 1 envoi A, 2 envoi B) ; OUT 1 entree.
// custom = false : la chaine d'avant (l'ordre des pedales), jouee au bit pres ;
// le modele n'est alors qu'une image de cette chaine (derive).
//==============================================================================
namespace Route
{
constexpr int kBB = Fx::kIds, kOUT = Fx::kIds + 1, kSrc = 6;

inline bool isPedal (int node) noexcept { return node >= 0 && node < Fx::kIds; }
inline bool isSplit (int node) noexcept { return isPedal (node) && Fx::typeOf (node) == Fx::SPLIT; }
inline bool isConsole (int node) noexcept { return isPedal (node) && Fx::typeOf (node) == Fx::CONSOLE; }
// 1.1.85 : nombre d'entrees / sorties de chaque Console (reglages ENTREES et SORTIES, 1 a 8), mis a jour par le processeur
inline std::atomic<int> gConIn[Fx::kIds], gConOut[Fx::kIds];
inline int conPorts (const std::atomic<int>* t, int node) noexcept { const int v = t[node].load (std::memory_order_relaxed); return v < 1 ? 4 : juce::jmin (8, v); }
inline int inPorts (int node) noexcept { return isConsole (node) ? conPorts (gConIn, node) : isSplit (node) ? 3 : 1; }
inline int outPorts (int node) noexcept { return node == kOUT ? 0 : isConsole (node) ? conPorts (gConOut, node) : isSplit (node) ? 3 : 1; }

struct Edge
{
    int from = 0, fromPort = 0, to = 0, toPort = 0;
    bool operator== (const Edge& o) const noexcept { return from == o.from && fromPort == o.fromPort && to == o.to && toPort == o.toPort; }
};

struct Model
{
    bool custom = false;
    int srcDest[kSrc] { kBB, kBB, kBB, kBB, kBB, kBB };
    std::vector<Edge> edges;

    bool has (const Edge& e) const { return std::find (edges.begin(), edges.end(), e) != edges.end(); }
    void add (const Edge& e) { if (! has (e)) edges.push_back (e); }
    void remove (const Edge& e) { edges.erase (std::remove (edges.begin(), edges.end(), e), edges.end()); }
};

// la chaine d'avant vue comme un patch : sources -> Biband -> pedales -> OUT ;
// Splitter : ses na pedales suivantes = voie A (envoi A ... retour A), puis nb = voie B
inline Model derive (const std::vector<int>& shown, const std::function<int (int id, int lane)>& laneCount)
{
    Model m;
    const int n = (int) shown.size();
    std::pair<int, int> prev { kBB, 0 };
    int s = 0;
    while (s < n)
    {
        const int id = shown[(size_t) s];
        m.add ({ prev.first, prev.second, id, 0 });
        if (isSplit (id))
        {
            const int na = juce::jlimit (0, n - 1 - s, laneCount (id, 0));
            const int nb = juce::jlimit (0, n - 1 - s - na, laneCount (id, 1));
            auto lane = [&] (int first, int count, int port)
            {
                if (count <= 0) return;
                std::pair<int, int> p { id, port };
                for (int j = first; j < first + count; ++j) { const int o = shown[(size_t) j]; m.add ({ p.first, p.second, o, 0 }); p = { o, 0 }; }
                m.add ({ p.first, p.second, id, port });
            };
            lane (s + 1, na, 1);
            lane (s + 1 + na, nb, 2);
            prev = { id, 0 };
            s += 1 + na + nb;
        }
        else { prev = { id, 0 }; ++s; }
    }
    m.add ({ prev.first, prev.second, kOUT, 0 });
    return m;
}

// garde ce qui existe encore (pedales affichees, prises valides)
inline void sanitize (Model& m, const std::vector<int>& shown)
{
    auto known = [&shown] (int node) { return node == kBB || node == kOUT || std::find (shown.begin(), shown.end(), node) != shown.end(); };
    m.edges.erase (std::remove_if (m.edges.begin(), m.edges.end(), [&] (const Edge& e)
    {
        return ! known (e.from) || ! known (e.to) || e.from == kOUT || e.to == e.from
            || e.fromPort < 0 || e.fromPort >= outPorts (e.from) || e.toPort < 0 || e.toPort >= inPorts (e.to);
    }), m.edges.end());
    for (auto& d : m.srcDest) if (! known (d)) d = kBB;
}

// relier X -> nouvelle pedale -> OUT a la place de X -> OUT
inline void insertBeforeOut (Model& m, int id)
{
    std::vector<Edge> keep, toOut;
    for (auto& e : m.edges) (e.to == kOUT ? toOut : keep).push_back (e);
    m.edges = keep;
    for (auto& e : toOut) m.add ({ e.from, e.fromPort, id, 0 });
    for (auto& d : m.srcDest) if (d == kOUT) d = id;
    m.add ({ id, 0, kOUT, 0 });
}

// retirer une pedale : ce qui y entrait va la ou elle sortait (port principal)
inline void spliceOut (Model& m, int id)
{
    std::vector<std::pair<int, int>> ins;
    std::vector<int> outs;
    for (auto& e : m.edges)
    {
        if (e.to == id && e.from != id) ins.push_back ({ e.from, e.fromPort });
        if (e.from == id && e.to != id && e.fromPort == 0) outs.push_back (e.to);
    }
    int firstOut = outs.empty() ? kOUT : outs.front();
    m.edges.erase (std::remove_if (m.edges.begin(), m.edges.end(), [id] (const Edge& e) { return e.from == id || e.to == id; }), m.edges.end());
    for (auto& i : ins) for (int o : outs) m.add ({ i.first, i.second, o, 0 });
    for (auto& d : m.srcDest) if (d == id) d = firstOut;
}

// le plan du fil audio. false : boucle ou trop de modules (le modele est refuse)
inline bool compile (const Model& m, const std::vector<int>& shown, Fx::Plan& plan)
{
    plan = {};
    if (! m.custom) return true;
    plan.custom = true;
    // operations : une par module (Splitter : 3)
    struct Op { Fx::Plan::Kind kind; int node; std::vector<int> ins; int link = -1; bool exact = false; int port = 0; };
    std::vector<Op> ops;
    std::map<int, int> first;   // module -> premiere operation
    std::map<int, int> conOut;  // Console -> premiere operation de sortie
    auto addOp = [&ops] (Fx::Plan::Kind k, int node, int port = 0) { ops.push_back ({ k, node, {}, -1, false, port }); return (int) ops.size() - 1; };
    first[kBB] = addOp (Fx::Plan::Biband, kBB);
    for (int id : shown)
    {
        if (isSplit (id))
        {
            const int a = addOp (Fx::Plan::SplitA, id), b = addOp (Fx::Plan::SplitB, id), o = addOp (Fx::Plan::SplitOut, id);
            ops[(size_t) b].link = a; ops[(size_t) o].link = b;
            first[id] = a;
        }
        else if (isConsole (id))
        {
            // n entrees (niveau), une somme, m sorties (niveau) : la somme alimente chaque sortie
            const int ni = inPorts (id), no = outPorts (id);
            first[id] = (int) ops.size();
            for (int p = 0; p < ni; ++p) addOp (Fx::Plan::ConIn, id, p);
            const int mix = addOp (Fx::Plan::ConMix, id);
            for (int p = 0; p < ni; ++p) ops[(size_t) mix].ins.push_back (first[id] + p);
            conOut[id] = (int) ops.size();
            for (int p = 0; p < no; ++p) { const int o = addOp (Fx::Plan::ConOut, id, p); ops[(size_t) o].ins.push_back (mix); }
        }
        else first[id] = addOp (Fx::Plan::Pedal, id);
    }
    first[kOUT] = addOp (Fx::Plan::Out, kOUT);
    auto producer = [&first, &conOut] (int node, int port) { return isConsole (node) ? conOut[node] + port : first[node] + (isSplit (node) ? (port == 0 ? 2 : port == 1 ? 0 : 1) : 0); };
    auto consumer = [&first] (int node, int port) { return first[node] + (isSplit (node) || isConsole (node) ? port : 0); };
    // bus : un par module qui recoit des sources ; celui du Biband d'abord (bus 0)
    std::vector<int> busNode;
    for (int s = 0; s < kSrc; ++s) if (m.srcDest[s] == kBB) { busNode.push_back (kBB); break; }
    for (int s = 0; s < kSrc; ++s) if (std::find (busNode.begin(), busNode.end(), m.srcDest[s]) == busNode.end()) busNode.push_back (m.srcDest[s]);
    if ((int) busNode.size() > Fx::Plan::kMaxBus) return false;
    plan.nBus = juce::jmax (1, (int) busNode.size());
    for (int s = 0; s < kSrc; ++s)
        plan.srcBus[s] = (juce::int8) (std::find (busNode.begin(), busNode.end(), m.srcDest[s]) - busNode.begin());
    // entrees : -1 - bus pour un bus, sinon l'operation qui produit
    for (int b = 0; b < (int) busNode.size(); ++b) ops[(size_t) consumer (busNode[(size_t) b], 0)].ins.push_back (-1 - b);
    for (auto& e : m.edges)
    {
        if (e.toPort >= inPorts (e.to) || e.fromPort >= outPorts (e.from)) continue;   // prise de Console qui n'existe plus
        ops[(size_t) consumer (e.to, e.toPort)].ins.push_back (producer (e.from, e.fromPort));
    }
    // dependances (entrees + liens du Splitter), puis ce qui mene a OUT
    const int nOps = (int) ops.size();
    std::vector<std::vector<int>> deps ((size_t) nOps);
    for (int i = 0; i < nOps; ++i)
    {
        for (int x : ops[(size_t) i].ins) if (x >= 0) deps[(size_t) i].push_back (x);
        if (ops[(size_t) i].link >= 0) deps[(size_t) i].push_back (ops[(size_t) i].link);
    }
    {   // une boucle, meme hors du chemin vers OUT : refusee
        std::vector<int> deg ((size_t) nOps, 0), q;
        for (int i = 0; i < nOps; ++i) deg[(size_t) i] = (int) deps[(size_t) i].size();
        for (int i = 0; i < nOps; ++i) if (deg[(size_t) i] == 0) q.push_back (i);
        int seen = 0;
        while (! q.empty())
        {
            const int i = q.back(); q.pop_back(); ++seen;
            for (int j = 0; j < nOps; ++j)
                for (int d : deps[(size_t) j]) if (d == i && --deg[(size_t) j] == 0) q.push_back (j);
        }
        if (seen != nOps) return false;
    }
    std::vector<bool> need ((size_t) nOps, false);
    std::vector<int> stack { first[kOUT] };
    while (! stack.empty())
    {
        const int i = stack.back(); stack.pop_back();
        if (need[(size_t) i]) continue;
        need[(size_t) i] = true;
        for (int d : deps[(size_t) i]) stack.push_back (d);
    }
    // tri topologique (Kahn) des operations utiles
    std::vector<int> indeg ((size_t) nOps, 0), order;
    for (int i = 0; i < nOps; ++i) if (need[(size_t) i]) for (int d : deps[(size_t) i]) if (need[(size_t) d]) ++indeg[(size_t) i];
    std::vector<int> ready;
    for (int i = 0; i < nOps; ++i) if (need[(size_t) i] && indeg[(size_t) i] == 0) ready.push_back (i);
    while (! ready.empty())
    {
        std::sort (ready.begin(), ready.end(), std::greater<int>());   // ordre stable : les modules dans l'ordre des cases
        const int i = ready.back(); ready.pop_back();
        order.push_back (i);
        for (int j = 0; j < nOps; ++j)
            if (need[(size_t) j] && std::find (deps[(size_t) j].begin(), deps[(size_t) j].end(), i) != deps[(size_t) j].end())
                if (--indeg[(size_t) j] == 0) ready.push_back (j);
    }
    int needed = 0;
    for (bool b : need) needed += b ? 1 : 0;
    if ((int) order.size() != needed) return false;   // boucle
    if (needed > Fx::Plan::kMaxOps || order.back() != first[kOUT]) return false;
    std::vector<int> at ((size_t) nOps, -1);
    for (int k = 0; k < (int) order.size(); ++k) at[(size_t) order[(size_t) k]] = k;
    // Biband exact : nourri par le seul bus 0
    const auto& bb = ops[(size_t) first[kBB]];
    const bool exact = bb.ins.size() == 1 && bb.ins[0] == -1;
    plan.busBiband[0] = exact;
    plan.nOps = (int) order.size();
    for (int k = 0; k < plan.nOps; ++k)
    {
        const auto& o = ops[(size_t) order[(size_t) k]];
        auto& p = plan.ops[k];
        p.kind = o.kind;
        p.id = (juce::int8) (isPedal (o.node) ? o.node : 0);
        p.link = (juce::int8) (o.link >= 0 ? at[(size_t) o.link] : -1);
        p.port = (juce::int8) o.port;
        p.exact = o.kind == Fx::Plan::Biband && exact;
        p.nIn = 0;
        for (int x : o.ins)
        {
            if (p.nIn >= Fx::Plan::kMaxIn) break;
            p.in[p.nIn++] = (juce::int8) (x < 0 ? -1 - x : Fx::Plan::kOpBase + at[(size_t) x]);
        }
    }
    return true;
}

// une boucle si on ajoute ce cable ?
inline bool makesLoop (const Model& m, const Edge& e, const std::vector<int>& shown)
{
    Model t = m;
    t.custom = true;
    t.add (e);
    Fx::Plan p;
    return ! compile (t, shown, p);
}
} // namespace Route
