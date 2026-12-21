#include "RoamingModel.h"

#include <algorithm>
#include <cmath>

namespace Gibson
{
    namespace
    {
        // Farther than this from home, it is away.
        constexpr float AwayDistance = 0.05f;
        constexpr float ShadowSpread = 0.4f;
        constexpr float ShadowOpacity = 0.35f;
        constexpr float ShadowBlur = 0.2f;
    }

    bool AddRoamingModel(LandGeometry& out, const std::shared_ptr<const ModelMesh>& model, const std::string& id, Vec3 home, float scale, Vec3 tint,
        bool mobile, const ModelRoam& roam, const LandPick& pick)
    {
        FigurePose pose{home.x, home.y, home.z, 0, false};
        if (roam.place)
        {
            pose = roam.place(id, home.x, home.y, home.z, mobile, roam.bounds);
        }
        const float height = scale * model->size.y;
        const float y = pose.y + (pose.walking ? WalkBob(roam.now, height) : 0.0f);
        AddModelInstance(out, model, {{pose.x, y, pose.z}, scale, {tint.x, tint.y, tint.z}, 0, pose.yaw});
        const float half = scale * std::max(model->size.x, model->size.z) * ShadowSpread;
        out.shadows.push_back({{pose.x, pose.z}, {half, half}, half, ShadowOpacity, ShadowBlur, pose.y});
        const bool away = std::hypot(pose.x - home.x, pose.z - home.z) > AwayDistance || std::fabs(pose.y - home.y) > AwayDistance;
        if (away)
        {
            // Turning, it reaches as far as its widest side either way.
            const float reach = scale * std::max(model->size.x, model->size.z) / 2;
            LandPick own = pick;
            own.anchor = {pose.x, y + height, pose.z};
            // Walking about, it can be picked up and dropped like the other figures.
            if (mobile)
            {
                own.figure = id;
            }
            out.boxes.push_back({{pose.x - reach, y, pose.z - reach}, {pose.x + reach, y + height, pose.z + reach}, own});
        }
        return away;
    }
}
