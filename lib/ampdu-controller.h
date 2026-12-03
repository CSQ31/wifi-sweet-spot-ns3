/*
 * A-MPDU size control algorithms.
 *
 * Pure decision logic: given the current maximum A-MPDU size of an AP and the
 * latency measured for the VoIP flows behind it, return the next size. It
 * does not touch any ns-3 object, so it can be reused by any scenario and
 * tested in isolation. Applying the size is done by ampdu-actuator.h and the
 * periodic loop by central-aggregation-manager.h.
 *
 * Algorithms (Saldana et al., "Finding the Sweet Spot for Frame Aggregation
 * in 802.11 WLANs", IEEE Commun. Lett. 2021):
 *   noagg   aggregation always disabled (max A-MPDU = 0)
 *   always  aggregation always at the maximum size
 *   m1      Method #1: linear decrease / linear increase
 *           (v199 methodAdjustAmpdu=0)
 *   m2      Method #2: geometric decrease / geometric increase
 *           (v199 methodAdjustAmpdu=3; v199b11-b16 only change its factors)
 */

#ifndef SWEETSPOT_AMPDU_CONTROLLER_H
#define SWEETSPOT_AMPDU_CONTROLLER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sweetspot
{

/**
 * Parameters shared by all the algorithms. Each algorithm uses only some of
 * them.
 */
struct ControllerParams
{
    double latencyBudget = 0.004; ///< maximum VoIP latency tolerated [s]
    uint32_t minAmpdu = 1600;     ///< lowest size set by m1/m2 [bytes] (MTU + 100)
    uint32_t maxAmpdu = 65535;    ///< highest size [bytes]
    uint32_t step = 3000;         ///< m1: increase step [bytes]
    uint32_t aggressiveness = 10; ///< m1: the decrease step is aggressiveness * step
    double m2Increase = 2.0;      ///< m2: factor applied below the budget
    double m2Decrease = 0.618;    ///< m2: factor applied at or above the budget
};

/**
 * What a controller sees about one AP in one control interval.
 */
struct ControllerInput
{
    /// Highest average latency [s] of the VoIP flows associated to the AP in
    /// the last interval; 0 if no VoIP flow received packets (as in v199).
    double maxVoipDelay = 0.0;
    /// Average latency [s] of each of those VoIP flows, for algorithms that
    /// need more than the maximum.
    std::vector<double> voipDelays;
    double now = 0.0; ///< simulation time [s]
};

/**
 * Interface of an A-MPDU size control algorithm. One instance per AP, so an
 * algorithm may keep per-AP history.
 */
class AmpduController
{
  public:
    virtual ~AmpduController() = default;

    /**
     * @return the algorithm name, as given to CreateController
     */
    virtual std::string GetName() const = 0;

    /**
     * @return the maximum A-MPDU size [bytes] the AP starts with
     */
    virtual uint32_t GetInitialSize() const = 0;

    /**
     * @return false if the size never changes, so no periodic control is needed
     */
    virtual bool IsDynamic() const
    {
        return true;
    }

    /**
     * Compute the next maximum A-MPDU size.
     *
     * @param current the size currently set in the AP [bytes]
     * @param input measurements of the last control interval
     * @return the size to set [bytes]
     */
    virtual uint32_t Update(uint32_t current, const ControllerInput& input) = 0;

    /**
     * Forget the history, e.g. after a handoff. Stateless algorithms ignore it.
     */
    virtual void Reset()
    {
    }
};

/**
 * Fixed size: "noagg" (0 bytes) or "always" (maximum size).
 */
class FixedController : public AmpduController
{
  public:
    /**
     * @param name algorithm name
     * @param size the fixed size [bytes]
     */
    FixedController(std::string name, uint32_t size);
    std::string GetName() const override;
    uint32_t GetInitialSize() const override;
    bool IsDynamic() const override;
    uint32_t Update(uint32_t current, const ControllerInput& input) override;

  private:
    std::string m_name; ///< algorithm name
    uint32_t m_size;    ///< fixed size [bytes]
};

/**
 * Method #1: above the budget, decrease by aggressiveness * step; otherwise
 * increase by step.
 */
class LinearController : public AmpduController
{
  public:
    /**
     * @param params algorithm parameters
     */
    explicit LinearController(const ControllerParams& params);
    std::string GetName() const override;
    uint32_t GetInitialSize() const override;
    uint32_t Update(uint32_t current, const ControllerInput& input) override;

  private:
    ControllerParams m_params; ///< algorithm parameters
};

/**
 * Method #2: below the budget, multiply by m2Increase; otherwise multiply by
 * m2Decrease.
 */
class GeometricController : public AmpduController
{
  public:
    /**
     * @param params algorithm parameters
     */
    explicit GeometricController(const ControllerParams& params);
    std::string GetName() const override;
    uint32_t GetInitialSize() const override;
    uint32_t Update(uint32_t current, const ControllerInput& input) override;

  private:
    ControllerParams m_params; ///< algorithm parameters
};

/**
 * @return the names accepted by CreateController
 */
std::vector<std::string> GetControllerNames();

/**
 * Create a controller by name.
 *
 * @param name one of GetControllerNames()
 * @param params algorithm parameters
 * @return the controller, or nullptr if the name is unknown
 */
std::unique_ptr<AmpduController> CreateController(const std::string& name,
                                                  const ControllerParams& params);

} // namespace sweetspot

#endif // SWEETSPOT_AMPDU_CONTROLLER_H
