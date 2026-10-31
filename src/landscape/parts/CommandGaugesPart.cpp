#include "CommandGaugesPart.h"

namespace Gibson
{
    void CommandGaugesPart::Update(const SystemSnapshot&, LandContext& context)
    {
        if (!context.firstSample && context.hasArea)
        {
            SpawnCommandPulses(*context.pulses, *context.commands, context.district, context.remotes, context.now, context.dark,
                context.peerWireAnchors);
        }
    }

    void CommandGaugesPart::Build(LandContext& context, LandGeometry& out) const
    {
        const double memTotal = context.snapshot ? context.snapshot->memTotal : 0;
        BuildCommandGauges(context.district, *context.commands, context.remotes, memTotal, context.now, context.wallUs, context.dark, out,
            context.peerWireAnchors);
    }

    Motion CommandGaugesPart::MotionAt(const LandContext& context, float now) const
    {
        Motion motion = Motion::None;
        for (const LandCommand& command : *context.commands)
        {
            if (now - command.stoppedAt < FlashSeconds)
            {
                return Motion::Smooth;
            }
            if (Live(command.state))
            {
                motion = Motion::Heartbeat;
            }
        }
        return motion;
    }

    bool CommandGaugesPart::ChangesOverTime(const LandContext& context, float now) const
    {
        for (const LandCommand& command : *context.commands)
        {
            if (Live(command.state) || now - command.stoppedAt < FlashSeconds)
            {
                return true;
            }
        }
        return false;
    }
}
