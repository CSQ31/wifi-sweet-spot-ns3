#include "ampdu-controller.h"

#include <algorithm>
#include <utility>

namespace sweetspot
{

FixedController::FixedController(std::string name, uint32_t size)
    : m_name(std::move(name)),
      m_size(size)
{
}

std::string
FixedController::GetName() const
{
    return m_name;
}

uint32_t
FixedController::GetInitialSize() const
{
    return m_size;
}

bool
FixedController::IsDynamic() const
{
    return false;
}

uint32_t
FixedController::Update(uint32_t /* current */, const ControllerInput& /* input */)
{
    return m_size;
}

LinearController::LinearController(const ControllerParams& params)
    : m_params(params)
{
}

std::string
LinearController::GetName() const
{
    return "m1";
}

uint32_t
LinearController::GetInitialSize() const
{
    return m_params.maxAmpdu;
}

uint32_t
LinearController::Update(uint32_t current, const ControllerInput& input)
{
    if (input.maxVoipDelay > m_params.latencyBudget)
    {
        const uint32_t decrease = m_params.aggressiveness * m_params.step;
        if (current < decrease)
        {
            return m_params.minAmpdu;
        }
        return std::max(current - decrease, m_params.minAmpdu);
    }
    return std::min(current + m_params.step, m_params.maxAmpdu);
}

GeometricController::GeometricController(const ControllerParams& params)
    : m_params(params)
{
}

std::string
GeometricController::GetName() const
{
    return "m2";
}

uint32_t
GeometricController::GetInitialSize() const
{
    return m_params.maxAmpdu;
}

uint32_t
GeometricController::Update(uint32_t current, const ControllerInput& input)
{
    // Strictly below the budget increases (v199 tests '<' here, unlike m1)
    if (input.maxVoipDelay < m_params.latencyBudget)
    {
        return std::min(static_cast<uint32_t>(current * m_params.m2Increase), m_params.maxAmpdu);
    }
    return std::max(static_cast<uint32_t>(current * m_params.m2Decrease), m_params.minAmpdu);
}

std::vector<std::string>
GetControllerNames()
{
    return {"noagg", "always", "m1", "m2"};
}

std::unique_ptr<AmpduController>
CreateController(const std::string& name, const ControllerParams& params)
{
    if (name == "noagg")
    {
        return std::make_unique<FixedController>(name, 0);
    }
    if (name == "always")
    {
        return std::make_unique<FixedController>(name, params.maxAmpdu);
    }
    if (name == "m1")
    {
        return std::make_unique<LinearController>(params);
    }
    if (name == "m2")
    {
        return std::make_unique<GeometricController>(params);
    }
    return nullptr;
}

} // namespace sweetspot
