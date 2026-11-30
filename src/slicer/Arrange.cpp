#include "slicer/Arrange.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRep_Builder.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax1.hxx>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fw {

namespace {

struct Item {
    int index;
    double x0, y0, z0, w, d, h;   // w/d: Abmessungen in der urspruenglichen Lage
    bool turned = false;
    double W() const { return turned ? d : w; }
    double D() const { return turned ? w : d; }
};

struct Row { double y, depth, used; };
struct Plate { std::vector<Row> rows; double usedY = 0; std::vector<Item> items; std::vector<double> px, py; };

// Zeilenweises First-Fit. In bestehende Zeilen wird jede Lage probiert;
// eine neue Zeile beginnt bevorzugt hochkant (narrow) oder quer.
std::vector<Plate> pack(const std::vector<Item>& items, double W, double H, double spacing, bool narrow)
{
    std::vector<Plate> plates;
    for (Item it : items) {
        const bool canTurn = it.d <= W + 1e-6 && it.w <= H + 1e-6;
        const bool canKeep = it.w <= W + 1e-6 && it.d <= H + 1e-6;
        std::vector<bool> options;
        if (canKeep) options.push_back(false);
        if (canTurn && std::abs(it.w - it.d) > 1e-6) options.push_back(true);
        // Bevorzugte Lage fuer neue Zeilen zuerst
        std::stable_sort(options.begin(), options.end(), [&](bool a, bool b) {
            Item ia = it, ib = it; ia.turned = a; ib.turned = b;
            return narrow ? ia.D() > ib.D() + 1e-6 : ia.D() < ib.D() - 1e-6;
        });
        bool placed = false;
        for (auto& p : plates) {
            for (auto& r : p.rows) {
                const double x = r.used > 0 ? r.used + spacing : 0.0;
                for (bool t : options) {
                    it.turned = t;
                    if (it.D() <= r.depth + 1e-6 && x + it.W() <= W + 1e-6) {
                        p.items.push_back(it); p.px.push_back(x); p.py.push_back(r.y);
                        r.used = x + it.W();
                        placed = true;
                        break;
                    }
                }
                if (placed) break;
            }
            if (placed) break;
            const double y = p.rows.empty() ? 0.0 : p.usedY + spacing;
            for (bool t : options) {
                it.turned = t;
                if (y + it.D() <= H + 1e-6) {
                    p.rows.push_back({y, it.D(), it.W()});
                    p.usedY = y + it.D();
                    p.items.push_back(it); p.px.push_back(0.0); p.py.push_back(y);
                    placed = true;
                    break;
                }
            }
            if (placed) break;
        }
        if (!placed) {
            it.turned = options.front();
            Plate p;
            p.rows.push_back({0.0, it.D(), it.W()});
            p.usedY = it.D();
            p.items.push_back(it); p.px.push_back(0.0); p.py.push_back(0.0);
            plates.push_back(std::move(p));
        }
    }
    return plates;
}

double usedArea(const std::vector<Plate>& plates)
{
    double a = 0;
    for (const auto& p : plates) {
        double maxX = 0;
        for (const auto& r : p.rows) maxX = std::max(maxX, r.used);
        a += maxX * p.usedY;
    }
    return a;
}

} // namespace

ArrangeResult arrangeOnBed(const std::vector<TopoDS_Shape>& parts, double W, double H, double maxZ, double spacing)
{
    ArrangeResult res;
    std::vector<Item> items;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].IsNull()) continue;
        Bnd_Box b;
        BRepBndLib::AddOptimal(parts[i], b, Standard_False, Standard_False);
        if (b.IsVoid()) continue;
        Item it{};
        it.index = static_cast<int>(i);
        double x1, y1, z1;
        b.Get(it.x0, it.y0, it.z0, x1, y1, z1);
        it.w = x1 - it.x0; it.d = y1 - it.y0; it.h = z1 - it.z0;
        const bool fits = it.w <= W + 1e-6 && it.d <= H + 1e-6;
        const bool fitsTurned = it.d <= W + 1e-6 && it.w <= H + 1e-6;
        if (it.h > maxZ + 1e-6 || (!fits && !fitsTurned)) { res.tooBig.push_back(it.index); continue; }
        items.push_back(it);
    }
    // Groesste Teile zuerst (laengere Seite, dann Flaeche)
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        const double la = std::max(a.w, a.d), lb = std::max(b.w, b.d);
        if (std::abs(la - lb) > 1e-6) return la > lb;
        return a.w * a.d > b.w * b.d;
    });

    // Beide Strategien probieren: weniger Betten, dann kleinere belegte Flaeche
    std::vector<Plate> plates = pack(items, W, H, spacing, false);
    {
        std::vector<Plate> other = pack(items, W, H, spacing, true);
        if (other.size() < plates.size() || (other.size() == plates.size() && usedArea(other) < usedArea(plates) - 1e-6))
            plates = std::move(other);
    }

    for (auto& p : plates) {
        BedPlate bp;
        double maxX = 0;
        for (const auto& r : p.rows) maxX = std::max(maxX, r.used);
        bp.sizeX = maxX;
        bp.sizeY = p.usedY;
        // Teile in der Zeile mittig in der Zeilentiefe, Gruppe um den Ursprung
        BRep_Builder bb;
        TopoDS_Compound comp;
        bb.MakeCompound(comp);
        std::vector<size_t> order(p.items.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return p.items[a].index < p.items[b].index; });
        for (size_t k : order) {
            const Item& it = p.items[k];
            const TopoDS_Shape& s = parts[static_cast<size_t>(it.index)];
            double rowDepth = it.D();
            for (const auto& r : p.rows) if (std::abs(r.y - p.py[k]) < 1e-9) rowDepth = r.depth;
            gp_Trsf rot;
            double x0 = it.x0, y0 = it.y0;
            if (it.turned) {
                // 90 Grad um Z: (x, y) -> (-y, x); neue Unterkante links/vorne aus dem Begrenzungsquader
                rot.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), M_PI / 2);
                Bnd_Box b;
                BRepBndLib::AddOptimal(BRepBuilderAPI_Transform(s, rot, true).Shape(), b, Standard_False, Standard_False);
                double x1, y1, z0, z1;
                b.Get(x0, y0, z0, x1, y1, z1);
            }
            gp_Trsf move;
            move.SetTranslation(gp_Vec(p.px[k] - x0 - bp.sizeX / 2, p.py[k] + (rowDepth - it.D()) / 2 - y0 - bp.sizeY / 2, -it.z0));
            const gp_Trsf t = move * rot;
            bp.parts.push_back(it.index);
            bp.moves.push_back(t);
            bp.turned.push_back(it.turned);
            bb.Add(comp, BRepBuilderAPI_Transform(s, t, true).Shape());
        }
        bp.shape = comp;
        res.plates.push_back(std::move(bp));
    }
    return res;
}

} // namespace fw
