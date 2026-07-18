#include "UI/Radar/XtcRadarGeometry.h"
#include "Telemetry/PcaPresentationTiming.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace
{
bool near(float a, float b, float epsilon = 0.001f)
{
    return std::abs(a - b) <= epsilon;
}
bool finitePoint(natambio::ui::RadarPoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}
bool finiteFrame(const natambio::ui::PcaTelemetryFrame& frame)
{
    return finitePoint(frame.topCentre)
        && finitePoint(frame.bottomCentre)
        && std::isfinite(frame.depth)
        && std::isfinite(frame.fieldHalfSpan)
        && std::isfinite(frame.latticeHalfSpan)
        && std::isfinite(frame.directionRadius);
}
bool finiteLayout(const natambio::ui::PcaScopeLayout& layout)
{
    return finitePoint(layout.aperture)
        && finitePoint(layout.listener)
        && finitePoint(layout.leftSource)
        && finitePoint(layout.rightSource)
        && finitePoint(layout.railLeft)
        && finitePoint(layout.railRight)
        && std::isfinite(layout.railY)
        && std::isfinite(layout.depth)
        && std::isfinite(layout.speakerHalfSpan)
        && std::isfinite(layout.outerHalfWidth)
        && finiteFrame(layout.telemetry);
}
} // namespace

int main()
{
    const auto at10 = natambio::ui::makeXtcRadarGeometry(400.0f, 260.0f, 10.0f);
    const auto at27 = natambio::ui::makeXtcRadarGeometry(400.0f, 260.0f, 27.0f);
    const auto at30 = natambio::ui::makeXtcRadarGeometry(400.0f, 260.0f, 30.0f);

    for (const auto& geometry : { at10, at27, at30 })
    {
        if (! finitePoint(geometry.listener)
            || ! finitePoint(geometry.leftSource)
            || ! finitePoint(geometry.rightSource)
            || geometry.radius <= 0.0f)
        {
            std::cerr << "Radar geometry produced non-finite or empty coordinates\n";
            return 1;
        }

        if (! near(geometry.leftSource.y, geometry.rightSource.y)
            || ! near(geometry.leftSource.x + geometry.rightSource.x,
                      geometry.listener.x * 2.0f)
            || geometry.leftSource.x >= geometry.listener.x
            || geometry.rightSource.x <= geometry.listener.x)
        {
            std::cerr << "Radar source bearings are not symmetric\n";
            return 1;
        }

        const auto projectionOrigin
            = natambio::ui::makePcaProjectionOrigin(geometry);
        const float projectionDepth
            = natambio::ui::makePcaProjectionDepth(geometry);
        const auto scope = natambio::ui::makePcaScopeLayout(
            geometry, 400.0f, 260.0f);
        if (! finitePoint(projectionOrigin)
            || ! near(projectionOrigin.x, geometry.listener.x)
            || ! near(projectionOrigin.y, geometry.leftSource.y)
            || ! near(projectionOrigin.y, geometry.rightSource.y)
            || ! near(projectionOrigin.y + projectionDepth, geometry.listener.y)
            || projectionDepth <= 0.0f)
        {
            std::cerr << "Radar configured XTC triangle is inconsistent\n";
            return 1;
        }

        if (! finiteLayout(scope)
            || ! near(scope.railLeft.x, geometry.leftSource.x)
            || ! near(scope.railRight.x, geometry.rightSource.x)
            || ! near(scope.railLeft.y, scope.railRight.y)
            || ! near(scope.railY, scope.railLeft.y)
            || ! near(scope.railLeft.x + scope.railRight.x,
                      geometry.listener.x * 2.0f)
            || scope.railY + 16.0f >= scope.aperture.y
            || scope.outerHalfWidth <= scope.speakerHalfSpan
            || ! near(scope.outerHalfWidth,
                       scope.telemetry.latticeHalfSpan)
            || scope.telemetry.topCentre.y <= scope.railY
            || scope.telemetry.topCentre.y >= scope.telemetry.bottomCentre.y
            || scope.telemetry.depth <= 0.0f
            || scope.telemetry.fieldHalfSpan <= 0.0f
            || scope.telemetry.fieldHalfSpan >= scope.telemetry.latticeHalfSpan
            || scope.aperture.y <= 12.0f
            || scope.aperture.y >= scope.listener.y)
        {
            std::cerr << "Radar scope layout lost its upper rail or speaker aperture\n";
            return 1;
        }
    }

    const auto lateral10 = at10.listener.x - at10.leftSource.x;
    const auto lateral27 = at27.listener.x - at27.leftSource.x;
    const auto lateral30 = at30.listener.x - at30.leftSource.x;
    if (! (lateral10 < lateral27 && lateral27 < lateral30))
    {
        std::cerr << "Radar lateral projection is not monotonic with azimuth\n";
        return 1;
    }

    const auto scope10 = natambio::ui::makePcaScopeLayout(
        at10, 400.0f, 260.0f);
    const auto scope27 = natambio::ui::makePcaScopeLayout(
        at27, 400.0f, 260.0f);
    const auto scope30 = natambio::ui::makePcaScopeLayout(
        at30, 400.0f, 260.0f);
    const auto sameFrame = [] (const natambio::ui::PcaTelemetryFrame& a,
                               const natambio::ui::PcaTelemetryFrame& b) {
        return near(a.topCentre.x, b.topCentre.x)
            && near(a.topCentre.y, b.topCentre.y)
            && near(a.bottomCentre.x, b.bottomCentre.x)
            && near(a.bottomCentre.y, b.bottomCentre.y)
            && near(a.depth, b.depth)
            && near(a.fieldHalfSpan, b.fieldHalfSpan)
            && near(a.latticeHalfSpan, b.latticeHalfSpan)
            && near(a.directionRadius, b.directionRadius);
    };
    const float railSpan10 = scope10.railRight.x - scope10.railLeft.x;
    const float railSpan27 = scope27.railRight.x - scope27.railLeft.x;
    const float railSpan30 = scope30.railRight.x - scope30.railLeft.x;
    if (! sameFrame(scope10.telemetry, scope27.telemetry)
        || ! sameFrame(scope27.telemetry, scope30.telemetry)
        || ! (railSpan10 < railSpan27 && railSpan27 < railSpan30))
    {
        std::cerr << "Radar telemetry frame changes with configured azimuth\n";
        return 1;
    }

    const auto frameIsStableAtSize = [&sameFrame] (float width, float height) {
        const auto geometry10 = natambio::ui::makeXtcRadarGeometry(
            width, height, 10.0f);
        const auto geometry30 = natambio::ui::makeXtcRadarGeometry(
            width, height, 30.0f);
        const auto layout10 = natambio::ui::makePcaScopeLayout(
            geometry10, width, height);
        const auto layout30 = natambio::ui::makePcaScopeLayout(
            geometry30, width, height);
        const auto& frame = layout10.telemetry;
        return sameFrame(frame, layout30.telemetry)
            && near(frame.topCentre.x, width * 0.5f)
            && near(frame.bottomCentre.x, width * 0.5f)
            && frame.topCentre.x - frame.latticeHalfSpan >= 0.0f
            && frame.topCentre.x + frame.latticeHalfSpan <= width
            && frame.topCentre.y >= 0.0f
            && frame.bottomCentre.y <= height
            && near(frame.depth,
                    frame.bottomCentre.y - frame.topCentre.y);
    };
    if (! frameIsStableAtSize(300.0f, 220.0f)
        || ! frameIsStableAtSize(614.0f, 470.0f))
    {
        std::cerr << "Radar telemetry frame is unstable across editor sizes\n";
        return 1;
    }

    for (const float t : { 0.0f, 0.25f, 0.50f, 0.80f, 1.0f })
    {
        for (const float ratio : { 0.018f, 0.50f, 1.0f })
        {
            const auto cross10 = natambio::ui::makePcaFieldCrossSection(
                scope10.telemetry, t, natambio::ui::pcaFieldReach,
                ratio, 0.35f);
            const auto cross27 = natambio::ui::makePcaFieldCrossSection(
                scope27.telemetry, t, natambio::ui::pcaFieldReach,
                ratio, 0.35f);
            const auto cross30 = natambio::ui::makePcaFieldCrossSection(
                scope30.telemetry, t, natambio::ui::pcaFieldReach,
                ratio, 0.35f);
            if (! finitePoint(cross10.centre)
                || ! std::isfinite(cross10.halfWidth)
                || ! std::isfinite(cross10.leftWidth)
                || ! std::isfinite(cross10.rightWidth)
                || ! near(cross10.centre.x, cross27.centre.x)
                || ! near(cross27.centre.x, cross30.centre.x)
                || ! near(cross10.centre.y, cross27.centre.y)
                || ! near(cross27.centre.y, cross30.centre.y)
                || ! near(cross10.halfWidth, cross27.halfWidth)
                || ! near(cross27.halfWidth, cross30.halfWidth)
                || ! near(cross10.leftWidth, cross27.leftWidth)
                || ! near(cross27.leftWidth, cross30.leftWidth)
                || ! near(cross10.rightWidth, cross27.rightWidth)
                || ! near(cross27.rightWidth, cross30.rightWidth))
            {
                std::cerr << "Radar field cross-section changes with speaker width\n";
                return 1;
            }
        }
    }

    const auto directTop = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 0.0f, natambio::ui::pcaFieldReach,
        0.018f, 0.0f);
    const auto directMiddle = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 0.5f, natambio::ui::pcaFieldReach,
        0.018f, 0.0f);
    const auto directTail = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 1.0f, natambio::ui::pcaFieldReach,
        0.018f, 0.0f);
    const auto diffuseTop = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 0.0f, natambio::ui::pcaFieldReach,
        1.0f, 0.0f);
    const auto diffuseMiddle = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 0.5f, natambio::ui::pcaFieldReach,
        1.0f, 0.0f);
    const auto diffuseTail = natambio::ui::makePcaFieldCrossSection(
        scope27.telemetry, 1.0f, natambio::ui::pcaFieldReach,
        1.0f, 0.0f);
    const float fieldScale = scope27.telemetry.fieldHalfSpan;
    if (! (directTop.halfWidth < fieldScale * 0.36f
            && directMiddle.halfWidth < fieldScale * 0.28f
            && directTail.halfWidth >= fieldScale * 0.115f
            && directTail.halfWidth < fieldScale * 0.14f
            && diffuseTop.halfWidth > fieldScale * 1.25f
            && diffuseMiddle.halfWidth > fieldScale * 0.95f
            && diffuseTail.halfWidth > fieldScale * 0.40f
            && diffuseTop.halfWidth > directTop.halfWidth * 3.5f
            && diffuseMiddle.halfWidth > directMiddle.halfWidth * 3.5f
            && diffuseTail.halfWidth > directTail.halfWidth * 3.5f))
    {
        std::cerr << "Radar coherent field is not slim or diffuse field is not broad\n";
        return 1;
    }

    const auto broad10 = natambio::ui::makePcaFieldCrossSection(
        scope10.telemetry, 0.35f, natambio::ui::pcaFieldReach, 1.0f, 0.0f);
    const auto broad30 = natambio::ui::makePcaFieldCrossSection(
        scope30.telemetry, 0.35f, natambio::ui::pcaFieldReach, 1.0f, 0.0f);
    const float broadMargin = scope30.telemetry.fieldHalfSpan * 0.10f;
    if (! (scope10.leftSource.x
                - (broad10.centre.x - broad10.halfWidth) > broadMargin
            && (broad10.centre.x + broad10.halfWidth)
                - scope10.rightSource.x > broadMargin
            && scope30.leftSource.x
                - (broad30.centre.x - broad30.halfWidth) > broadMargin
            && (broad30.centre.x + broad30.halfWidth)
                - scope30.rightSource.x > broadMargin))
    {
        std::cerr << "Radar field cannot extend beyond the configured speakers\n";
        return 1;
    }

    for (const float t : { 0.75f, 0.875f, 1.0f })
    {
        const auto neutralTail = natambio::ui::makePcaFieldCrossSection(
            scope27.telemetry, t, natambio::ui::pcaFieldReach,
            0.018f, 0.0f);
        const auto leftTail = natambio::ui::makePcaFieldCrossSection(
            scope27.telemetry, t, natambio::ui::pcaFieldReach,
            0.018f, -1.0f);
        const auto rightTail = natambio::ui::makePcaFieldCrossSection(
            scope27.telemetry, t, natambio::ui::pcaFieldReach,
            0.018f, 1.0f);
        if (neutralTail.halfWidth
                < scope27.telemetry.fieldHalfSpan * 0.115f
            || neutralTail.centre.x - leftTail.centre.x
                < scope27.telemetry.fieldHalfSpan * 0.34f
            || rightTail.centre.x - neutralTail.centre.x
                < scope27.telemetry.fieldHalfSpan * 0.34f
            || ! near(leftTail.centre.x + rightTail.centre.x,
                      neutralTail.centre.x * 2.0f)
            || ! (leftTail.leftWidth > leftTail.rightWidth
                  && rightTail.rightWidth > rightTail.leftWidth)
            || near(leftTail.centre.x, scope27.listener.x)
            || near(rightTail.centre.x, scope27.listener.x))
        {
            std::cerr << "Radar field tail pinches or is forced onto the listener\n";
            return 1;
        }
    }

    const auto outerFan10 = natambio::ui::makePcaLatticeFan(
        scope10.telemetry, true, 1.0f);
    const auto outerFan30 = natambio::ui::makePcaLatticeFan(
        scope30.telemetry, true, 1.0f);
    if (! near(outerFan10.start.x, outerFan30.start.x)
        || ! near(outerFan10.start.y, outerFan30.start.y)
        || ! near(outerFan10.control1.x, outerFan30.control1.x)
        || ! near(outerFan10.control2.x, outerFan30.control2.x)
        || ! near(outerFan10.end.x, outerFan30.end.x)
        || ! near(outerFan10.end.y, outerFan30.end.y)
        || outerFan10.end.x - scope10.telemetry.bottomCentre.x
            < scope10.telemetry.latticeHalfSpan * 0.90f
        || near(outerFan10.end.x, scope10.listener.x)
        || near(outerFan10.start.x, scope10.rightSource.x))
    {
        std::cerr << "Radar lattice narrows with speaker geometry\n";
        return 1;
    }

    const auto hostile = natambio::ui::makeXtcRadarGeometry(
        -1.0f, 0.0f, std::numeric_limits<float>::quiet_NaN());
    if (! finitePoint(hostile.listener)
        || ! finitePoint(hostile.leftSource)
        || ! finitePoint(hostile.rightSource)
        || hostile.radius <= 0.0f)
    {
        std::cerr << "Radar geometry did not sanitize hostile inputs\n";
        return 1;
    }
    const auto hostileScope = natambio::ui::makePcaScopeLayout(
        hostile, -1.0f, std::numeric_limits<float>::quiet_NaN());
    if (! finiteLayout(hostileScope)
        || hostileScope.depth < 0.0f
        || hostileScope.speakerHalfSpan < 0.0f
        || hostileScope.telemetry.depth < 0.0f
        || ! near(hostileScope.telemetry.depth,
                  hostileScope.telemetry.bottomCentre.y
                    - hostileScope.telemetry.topCentre.y)
        || hostileScope.telemetry.topCentre.y < 0.0f
        || hostileScope.telemetry.bottomCentre.y > 1.0f)
    {
        std::cerr << "Radar scope layout did not sanitize hostile inputs\n";
        return 1;
    }

    const auto normalLevel = natambio::ui::makeStereoFieldState(0.30f, 0.12f, -0.35f);
    const auto quietCopy = natambio::ui::makeStereoFieldState(0.003f, 0.0012f, -0.35f);
    if (! near(normalLevel.balance, quietCopy.balance, 1.0e-5f)
        || ! near(normalLevel.spread, quietCopy.spread, 1.0e-5f))
    {
        std::cerr << "Radar stereo geometry changes with absolute signal level\n";
        return 1;
    }

    const auto mono = natambio::ui::makeStereoFieldState(0.25f, 0.25f, 1.0f);
    const auto inverted = natambio::ui::makeStereoFieldState(0.25f, 0.25f, -1.0f);
    const auto hardRight = natambio::ui::makeStereoFieldState(0.0f, 0.25f, 0.0f);
    if (! near(mono.spread, 0.0f) || ! near(inverted.spread, 1.0f)
        || ! near(hardRight.balance, 1.0f))
    {
        std::cerr << "Radar stereo geometry endpoints are incorrect\n";
        return 1;
    }

    if (! near(natambio::ui::pcaFieldReach, 0.88f)
        || ! near(natambio::ui::pcaFieldReach
                    + natambio::ui::pcaAuraMaxExtension, 0.96f)
        || natambio::ui::pcaFieldReach
                    + natambio::ui::pcaAuraMaxExtension >= 1.0f)
    {
        std::cerr << "Radar PCA body and aura exceed the telemetry frame\n";
        return 1;
    }

    const float coreEndpoint = scope27.telemetry.topCentre.y
        + scope27.telemetry.depth * natambio::ui::pcaFieldReach;
    const float auraEndpoint = scope27.telemetry.topCentre.y
        + scope27.telemetry.depth * (natambio::ui::pcaFieldReach
                            + natambio::ui::pcaAuraMaxExtension);
    if (! (coreEndpoint > scope27.telemetry.topCentre.y
            && coreEndpoint < auraEndpoint
            && auraEndpoint < scope27.telemetry.bottomCentre.y))
    {
        std::cerr << "Radar measured field does not fit its telemetry frame\n";
        return 1;
    }

    const auto listenerCentre = natambio::ui::makeListenerDirectionTarget(
        scope27, 1.0f, 0.0f, 0.0f);
    const auto listenerLeft = natambio::ui::makeListenerDirectionTarget(
        scope27, 1.0f, 1.0f, -1.0f);
    const auto listenerRight = natambio::ui::makeListenerDirectionTarget(
        scope27, 1.0f, -1.0f, 1.0f);
    const auto listenerLeftSignFlipped = natambio::ui::makeListenerDirectionTarget(
        scope27, -1.0f, -1.0f, -1.0f);
    const auto listenerPureSide = natambio::ui::makeListenerDirectionTarget(
        scope27, 0.0f, 1.0f, -1.0f);
    const auto listenerHostile = natambio::ui::makeListenerDirectionTarget(
        scope27, std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN());
    const auto listenerLeft10 = natambio::ui::makeListenerDirectionTarget(
        scope10, 1.0f, 1.0f, -1.0f);
    const auto listenerLeft30 = natambio::ui::makeListenerDirectionTarget(
        scope30, 1.0f, 1.0f, -1.0f);
    const float leftDistance = std::hypot(
        listenerLeft.x - scope27.listener.x,
        listenerLeft.y - scope27.listener.y);
    const float centreDistance = std::hypot(
        listenerCentre.x - scope27.listener.x,
        listenerCentre.y - scope27.listener.y);
    const float rightDistance = std::hypot(
        listenerRight.x - scope27.listener.x,
        listenerRight.y - scope27.listener.y);
    const float nearSideBelow = natambio::ui::makeSignedPcaLateral(
        0.079f, std::sqrt(1.0f - 0.079f * 0.079f), 0.0f);
    const float nearSideAbove = natambio::ui::makeSignedPcaLateral(
        0.081f, std::sqrt(1.0f - 0.081f * 0.081f), 0.0f);
    if (! near(listenerCentre.x, scope27.listener.x)
        || ! (listenerCentre.y < scope27.listener.y)
        || ! (listenerLeft.x < listenerCentre.x
              && listenerRight.x > listenerCentre.x)
        || ! near(listenerLeft.x + listenerRight.x,
                  listenerCentre.x * 2.0f)
        || ! near(listenerLeftSignFlipped.x, listenerLeft.x)
        || ! near(listenerLeftSignFlipped.y, listenerLeft.y)
        || ! near(listenerPureSide.x, listenerLeft.x)
        || ! near(listenerPureSide.y, listenerLeft.y)
        || ! near(listenerLeft10.x, listenerLeft.x)
        || ! near(listenerLeft10.y, listenerLeft.y)
        || ! near(listenerLeft30.x, listenerLeft.x)
        || ! near(listenerLeft30.y, listenerLeft.y)
        || ! near(leftDistance, scope27.telemetry.directionRadius)
        || ! near(centreDistance, scope27.telemetry.directionRadius)
        || ! near(rightDistance, scope27.telemetry.directionRadius)
        || ! (listenerLeft10.x < scope10.leftSource.x)
        || std::abs(nearSideBelow - nearSideAbove) > 0.05f
        || ! finitePoint(listenerHostile))
    {
        std::cerr << "Radar listener-direction bearing is not signed or stable\n";
        return 1;
    }

    const auto projectedMid
        = natambio::ui::makePcaProjectionVector(1.0f, 0.0f, 100.0f);
    const auto projectedLeft
        = natambio::ui::makePcaProjectionVector(0.0f, 1.0f, 100.0f);
    const auto projectedRight
        = natambio::ui::makePcaProjectionVector(0.0f, -1.0f, 100.0f);
    const auto hostileProjection = natambio::ui::makePcaProjectionVector(
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(), -1.0f);
    if (! near(projectedMid.x, 0.0f) || ! near(projectedMid.y, 100.0f)
        || ! near(projectedLeft.x, -100.0f) || ! near(projectedLeft.y, 0.0f)
        || ! near(projectedRight.x, 100.0f) || ! near(projectedRight.y, 0.0f)
        || ! finitePoint(hostileProjection))
    {
        std::cerr << "Radar Mid/Side axis transform is incorrect\n";
        return 1;
    }

    if (! near(natambio::ui::pcaAuraTargetForRelativeDb(1.0f), 0.0f)
        || ! near(natambio::ui::pcaAuraTargetForRelativeDb(4.5f), 0.5f)
        || ! near(natambio::ui::pcaAuraTargetForRelativeDb(8.0f), 1.0f)
        || ! near(natambio::ui::pcaAuraMaxExtension, 0.08f))
    {
        std::cerr << "Radar programme-energy aura range is incorrect\n";
        return 1;
    }

    const auto gainForDb = [] (float db) noexcept {
        return std::pow(10.0f, db / 20.0f);
    };
    natambio::ui::ProgrammeEnergyAura aura;
    aura.update(gainForDb(-30.0f), gainForDb(-30.0f), true, 1.0f / 60.0f);
    if (! aura.hasBaseline() || ! near(aura.getBaselineDb(), -30.0f, 0.01f)
        || ! near(aura.getStrength(), 0.0f))
    {
        std::cerr << "Radar aura did not seed quietly from the first active level\n";
        return 1;
    }

    for (int frame = 0; frame < 60; ++frame)
        aura.update(gainForDb(-30.0f), gainForDb(-30.0f), true, 1.0f / 60.0f);

    for (int frame = 0; frame < 18; ++frame)
        aura.update(gainForDb(-22.0f), gainForDb(-22.0f), true, 1.0f / 60.0f);
    if (aura.getStrength() < 0.90f || aura.getStrength() > 1.0f)
    {
        std::cerr << "Radar aura attack does not follow a positive programme accent\n";
        return 1;
    }

    const float frozenBaseline = aura.getBaselineDb();
    const float strengthBeforeSilence = aura.getStrength();
    for (int frame = 0; frame < 42; ++frame)
        aura.update(0.0f, 0.0f, false, 1.0f / 60.0f);
    if (! near(aura.getBaselineDb(), frozenBaseline, 1.0e-5f)
        || aura.getStrength() > strengthBeforeSilence * 0.011f)
    {
        std::cerr << "Radar aura did not freeze its baseline and release through silence\n";
        return 1;
    }

    aura.reset();
    if (aura.hasBaseline() || ! near(aura.getStrength(), 0.0f))
    {
        std::cerr << "Radar aura did not reset for a new writer session\n";
        return 1;
    }
    aura.update(gainForDb(-30.0f), gainForDb(-30.0f), true, 1.0f / 60.0f);
    for (int frame = 0; frame < 60; ++frame)
        aura.update(gainForDb(-30.0f), gainForDb(-30.0f), true, 1.0f / 60.0f);
    for (int frame = 0; frame < 1200; ++frame)
        aura.update(gainForDb(-22.0f), gainForDb(-22.0f), true, 1.0f / 60.0f);
    if (! near(aura.getBaselineDb(), -22.0f, 0.10f)
        || aura.getStrength() > 0.05f)
    {
        std::cerr << "Radar aura baseline did not adapt to a differently mastered programme\n";
        return 1;
    }

    natambio::ui::ProgrammeEnergyAura quietMaster;
    natambio::ui::ProgrammeEnergyAura loudMaster;
    quietMaster.update(gainForDb(-50.0f), gainForDb(-50.0f), true, 1.0f / 60.0f);
    loudMaster.update(gainForDb(-20.0f), gainForDb(-20.0f), true, 1.0f / 60.0f);
    for (int frame = 0; frame < 60; ++frame)
    {
        quietMaster.update(gainForDb(-50.0f), gainForDb(-50.0f),
                           true, 1.0f / 60.0f);
        loudMaster.update(gainForDb(-20.0f), gainForDb(-20.0f),
                          true, 1.0f / 60.0f);
    }
    quietMaster.update(gainForDb(-45.5f), gainForDb(-45.5f), true, 1.0f / 60.0f);
    loudMaster.update(gainForDb(-15.5f), gainForDb(-15.5f), true, 1.0f / 60.0f);
    if (! near(quietMaster.getStrength(), loudMaster.getStrength(), 1.0e-5f))
    {
        std::cerr << "Radar aura is not invariant to programme mastering level\n";
        return 1;
    }

    const float attackCoefficient = natambio::ui::pcaAuraCoefficient99(
        natambio::ui::pcaAuraAttack99Seconds, 1.0f / 60.0f);
    const float releaseCoefficient = natambio::ui::pcaAuraCoefficient99(
        natambio::ui::pcaAuraRelease99Seconds, 1.0f / 60.0f);
    const float attackAfter300Ms = 1.0f - std::pow(1.0f - attackCoefficient, 18.0f);
    const float releaseAfter700Ms = std::pow(1.0f - releaseCoefficient, 42.0f);
    if (! near(attackAfter300Ms, 0.99f, 1.0e-5f)
        || ! near(releaseAfter700Ms, 0.01f, 1.0e-5f))
    {
        std::cerr << "Radar aura attack/release timing is incorrect\n";
        return 1;
    }

    const float baselineBeforeHostile = quietMaster.getBaselineDb();
    quietMaster.update(std::numeric_limits<float>::quiet_NaN(),
                       std::numeric_limits<float>::infinity(),
                       true, std::numeric_limits<float>::quiet_NaN());
    if (! std::isfinite(quietMaster.getStrength())
        || ! near(quietMaster.getBaselineDb(), baselineBeforeHostile, 1.0e-5f))
    {
        std::cerr << "Radar aura did not sanitize hostile telemetry\n";
        return 1;
    }

    // Five 480-sample covariance blocks produce 2400 samples of declared NAE
    // latency.  The window centre is 1200 samples old, so its geometry belongs
    // 1200 samples ahead on the rendered-output timeline.
    const auto presentation = natambio::telemetry::pcaPresentationSample(
        4800u, 2400, 2400);
    if (presentation != 6000u
        || natambio::telemetry::pcaPresentationIsDue(5999u, presentation)
        || ! natambio::telemetry::pcaPresentationIsDue(6000u, presentation))
    {
        std::cerr << "PCA visual look-ahead is not aligned to the output timeline\n";
        return 1;
    }

    const auto saturated = natambio::telemetry::pcaPresentationSample(
        std::numeric_limits<std::uint64_t>::max() - 2u, 100, 0);
    if (saturated != std::numeric_limits<std::uint64_t>::max())
    {
        std::cerr << "PCA presentation timestamp did not saturate safely\n";
        return 1;
    }

    const float rawCoefficient
        = natambio::telemetry::visualBallisticsCoefficient(0.0f, 60.0f);
    const float vuCoefficient
        = natambio::telemetry::visualBallisticsCoefficient(300.0f, 60.0f);
    const float vuAfter300Ms = 1.0f - std::pow(1.0f - vuCoefficient, 18.0f);
    if (! near(rawCoefficient, 1.0f, 1.0e-6f)
        || ! near(vuAfter300Ms, 0.99f, 1.0e-5f))
    {
        std::cerr << "Radar response ballistics do not match their stated rise time\n";
        return 1;
    }

    return 0;
}
