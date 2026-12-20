#include "ServiceYard.h"

#include "ServiceFigure.h"
#include "Station.h"
#include "Geometry.h"
#include "ModelMesh.h"
#include "Theme.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Across, then the next row further in front of the pad.
        constexpr size_t Columns = 16;
        // Room for each robot to read apart from its neighbours.
        constexpr float Step = 0.7f;
        constexpr float FigureHeight = 0.46f;
        // The first row is where this computer's workers used to stand.
        constexpr float FrontGap = 0.75f;
        constexpr float ExtraLabelHeight = 0.16f;

        // Out from the pad's edge, still behind the first row of services.
        constexpr float FenceMargin = 0.12f;
        constexpr float FenceHeight = 0.5f;
        constexpr float FencePostStep = 0.25f;
        constexpr int FenceRails = 3;
        // Thin enough to read as a line.
        constexpr float FenceLine = 0.02f;
        // How much lighter the lines are while it runs (a model's glow).
        constexpr float FenceGlow = 0.25f;
        // Segments around each rounded corner.
        constexpr int FenceCornerSteps = 10;
        // Hovering a side: this deep around its line.
        constexpr float FencePickDepth = 0.2f;
        constexpr Vec3 FenceGrayDark = Hex(0x7d8696);
        constexpr Vec3 FenceGrayLight = Hex(0x9aa3b2);

        // Where figure `index` stands: across a row, then the next row toward the camera.
        void ServiceCell(const District& district, size_t index, float& x, float& z)
        {
            const size_t column = index % Columns;
            const size_t row = index / Columns;
            const float span = static_cast<float>(Columns - 1) * Step;
            const Vec3 center = LocalStationCenter(district);
            const float front = StationFrontEdge(center, LocalScale().padDepth) + FrontGap;
            x = center.x - span / 2 + static_cast<float>(column) * Step;
            z = front + static_cast<float>(row) * Step;
        }
    }

    std::string ServiceDetail(const SystemService& service)
    {
        std::string line = service.name + " — " + (service.active.empty() ? std::string("inactive") : service.active);
        if (!service.sub.empty())
        {
            line += " (" + service.sub + ")";
        }
        if (!service.fileState.empty())
        {
            line += ", " + service.fileState;
        }
        if (!service.description.empty())
        {
            line += "\n" + service.description;
        }
        return line;
    }

    void BuildServices(const District& district, const std::vector<SystemService>& services, bool dark, size_t extra, LandGeometry& out,
        const FigurePlacer& place, float now)
    {
        for (size_t i = 0; i < services.size(); ++i)
        {
            const SystemService& service = services[i];
            if (service.name.empty())
            {
                continue;
            }
            float x = 0;
            float z = 0;
            ServiceCell(district, i, x, z);
            const bool gray = ServiceGrayedOut(service);
            const bool resting = ServiceResting(service);
            float y = 0;
            float yaw = 0;
            float lift = 0;
            if (place)
            {
                // A helmet on the floor, or a failed one, stays where it is.
                const FigurePose pose = place(service.name, x, 0, z, !resting && service.active != "failed", {});
                x = pose.x;
                z = pose.z;
                y = pose.y + (pose.walking ? WalkBob(now, FigureHeight) : 0.0f);
                yaw = pose.yaw;
                lift = pose.lift;
            }
            AddServiceFigure(out, x, y, z, FigureHeight, ServiceBodyColor(service.name), ServiceLampColor(service.active), gray, resting, dark, service.name,
                ServiceDetail(service), yaw, lift);
        }
        if (extra > 0)
        {
            size_t after = 0;
            for (size_t i = 0; i < services.size(); ++i)
            {
                if (!services[i].name.empty())
                {
                    after = i + 1;
                }
            }
            float x = 0;
            float z = 0;
            ServiceCell(district, after, x, z);
            out.labels.push_back({"+" + std::to_string(extra), x, z, ExtraLabelHeight, PaletteFor(dark).subtext, 1});
        }
    }

    Vec3 FenceColor(const SystemService& service, bool dark)
    {
        if (service.active == "failed")
        {
            return LampRed;
        }
        if (ServiceGrayedOut(service))
        {
            return dark ? FenceGrayDark : FenceGrayLight;
        }
        // Running, or on its way (starting, stopping, reloading).
        return service.active == "active" ? SignalsFor(dark).trace : LampAmber;
    }

    std::vector<Vec3> FenceOutline(float width, float depth, float margin)
    {
        // Each corner's center, as the block's mesh has it, and its radii there plus the margin.
        const float cx = width * (0.5f - BlockCornerRadius), cz = depth * (0.5f - BlockCornerRadius);
        const float rx = width * BlockCornerRadius + margin, rz = depth * BlockCornerRadius + margin;
        const float centers[4][2] = {{cx, cz}, {-cx, cz}, {-cx, -cz}, {cx, -cz}};
        std::vector<Vec3> outline;
        for (int corner = 0; corner < 4; ++corner)
        {
            for (int s = 0; s <= FenceCornerSteps; ++s)
            {
                const float angle = (static_cast<float>(corner) + static_cast<float>(s) / FenceCornerSteps) * Pi / 2;
                outline.push_back({centers[corner][0] + rx * std::cos(angle), 0, centers[corner][1] + rz * std::sin(angle)});
            }
        }
        return outline;
    }

    namespace
    {
        // A face of four corners, wound to face `normal`.
        void Quad(ModelMesh& mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 normal)
        {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            for (const Vec3& p : {a, b, c, d})
            {
                ModelVertex vertex{{p.x, p.y, p.z}, {normal.x, normal.y, normal.z}, {1, 1, 1}};
                mesh.vertices.push_back(vertex);
            }
            const bool along = Dot(Cross(b - a, c - a), normal) >= 0;
            if (along)
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
            }
            else
            {
                mesh.indices.insert(mesh.indices.end(), {first, first + 2, first + 1, first, first + 3, first + 2});
            }
        }

        // A thin bar from `from` to `to`, `thick` across, its four long sides closed.
        void Bar(ModelMesh& mesh, Vec3 from, Vec3 to, float thick)
        {
            const Vec3 along = Normalize(to - from);
            // Across it: level for a rail, along x for a post.
            const Vec3 up = std::fabs(along.y) > 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
            const Vec3 side = Normalize(Cross(along, up)) * (thick / 2);
            const Vec3 lift = Normalize(Cross(side, along)) * (thick / 2);
            const Vec3 corners[4] = {side + lift, lift - side, Vec3{} - side - lift, side - lift};
            for (int i = 0; i < 4; ++i)
            {
                const Vec3 p = corners[i], q = corners[(i + 1) % 4];
                Quad(mesh, from + p, to + p, to + q, from + q, Normalize(p + q));
            }
            if (std::fabs(along.y) > 0.9f)
            {
                // A post's top shows.
                Quad(mesh, to + corners[0], to + corners[1], to + corners[2], to + corners[3], along);
            }
        }

        std::shared_ptr<const ModelMesh> MakeFenceMesh(float width, float depth)
        {
            auto mesh = std::make_shared<ModelMesh>();
            const std::vector<Vec3> outline = FenceOutline(width, depth, FenceMargin);
            // Rails along every leg of the outline.
            for (int rail = 1; rail <= FenceRails; ++rail)
            {
                const float y = FenceHeight * static_cast<float>(rail) / static_cast<float>(FenceRails) - FenceLine / 2;
                for (size_t i = 0; i < outline.size(); ++i)
                {
                    const Vec3 a = outline[i], b = outline[(i + 1) % outline.size()];
                    if (Length(b - a) > 1e-4f)
                    {
                        Bar(*mesh, a + Vec3{0, y, 0}, b + Vec3{0, y, 0}, FenceLine);
                    }
                }
            }
            // Posts evenly along its length.
            float length = 0;
            for (size_t i = 0; i < outline.size(); ++i)
            {
                length += Length(outline[(i + 1) % outline.size()] - outline[i]);
            }
            const int posts = std::max(4, static_cast<int>(std::lround(length / FencePostStep)));
            const float step = length / static_cast<float>(posts);
            float next = 0, walked = 0;
            for (size_t i = 0; i < outline.size(); ++i)
            {
                const Vec3 a = outline[i], b = outline[(i + 1) % outline.size()];
                const float leg = Length(b - a);
                while (next < walked + leg - 1e-4f)
                {
                    const Vec3 at = a + (b - a) * ((next - walked) / leg);
                    Bar(*mesh, at, at + Vec3{0, FenceHeight, 0}, FenceLine);
                    next += step;
                }
                walked += leg;
            }
            float reachX = 0, reachZ = 0;
            for (const ModelVertex& vertex : mesh->vertices)
            {
                reachX = std::max(reachX, std::fabs(vertex.position[0]));
                reachZ = std::max(reachZ, std::fabs(vertex.position[2]));
            }
            mesh->size = {reachX * 2, FenceHeight, reachZ * 2};
            return mesh;
        }

        // The same pad keeps the same mesh, so it is sent to the GPU once.
        std::shared_ptr<const ModelMesh> FenceMesh(float width, float depth)
        {
            static float lastWidth = -1, lastDepth = -1;
            static std::shared_ptr<const ModelMesh> last;
            if (!last || width != lastWidth || depth != lastDepth)
            {
                last = MakeFenceMesh(width, depth);
                lastWidth = width;
                lastDepth = depth;
            }
            return last;
        }
    }

    void BuildFence(const District& district, const SystemService& service, bool dark, LandGeometry& out)
    {
        const Vec3 center = LocalStationCenter(district);
        const float depth = LocalScale().padDepth;
        const float width = district.padLeft + district.padRight;
        // The pad is centered between its reaches, not on the CPU.
        const float midX = center.x + (district.padRight - district.padLeft) / 2;
        const bool lit = service.active == "failed" || !ServiceGrayedOut(service);
        const Vec3 color = FenceColor(service, dark);
        AddModelInstance(out, FenceMesh(width, depth), {{midX, 0, center.z}, 1, {color.x, color.y, color.z}, lit ? FenceGlow : 0});

        // Hover along each side.
        const float halfX = width / 2 + FenceMargin, halfZ = depth / 2 + FenceMargin;
        const std::string detail = ServiceDetail(service);
        const float pick = FencePickDepth / 2;
        const std::pair<Vec3, Vec3> sides[4] = {{{midX - halfX, 0, center.z + halfZ - pick}, {midX + halfX, FenceHeight, center.z + halfZ + pick}},
            {{midX - halfX, 0, center.z - halfZ - pick}, {midX + halfX, FenceHeight, center.z - halfZ + pick}},
            {{midX - halfX - pick, 0, center.z - halfZ}, {midX - halfX + pick, FenceHeight, center.z + halfZ}},
            {{midX + halfX - pick, 0, center.z - halfZ}, {midX + halfX + pick, FenceHeight, center.z + halfZ}}};
        for (const auto& [min, max] : sides)
        {
            out.boxes.push_back({min, max, {service.name, detail, {(min.x + max.x) / 2, FenceHeight, (min.z + max.z) / 2}}});
        }
    }
}
