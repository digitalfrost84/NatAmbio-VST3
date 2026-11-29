#ifndef XTC_FILTER_DESIGNER_H
#define XTC_FILTER_DESIGNER_H

#include "NatAmbioConstants.h"
#include <vector>

struct XtcDesignedFilters {
    std::vector<float> direct;       // Direct filter, shared by both speakers.
    std::vector<float> cross;        // Symmetric cross filter (equals crossLeft).
    std::vector<float> crossLeft;    // Cross filter feeding the LEFT speaker (from the right input).
    std::vector<float> crossRight;   // Cross filter feeding the RIGHT speaker (from the left input).
    bool asymmetric = false;         // crossLeft and crossRight differ.
    int sampleRate = 0;
    int itdSamples = 0;              // Rounded left/symmetric ITD (information only).
    int itdSamplesRight = 0;         // Rounded right ITD when asymmetric.
    int modelDelaySamples = 0;       // Bulk delay carried by every filter (fractional path).
    int latencySamples = 0;          // Host latency this design adds (== modelDelaySamples).
};

class XtcFilterDesigner {
public:
    static XtcDesignedFilters design(const XtcStereoConfig& config, int sampleRate);
    /** Read-only UI/test view of the exact ILD curve used by FIR design. */
    static double evaluateIldDb(double frequencyHz, double azimuthDegrees,
                                double alpha, double slopeStartHz);

    /**
     * Upstream xtc_model_delay(): the 1.33 ms bulk delay of the fractional
     * path, as a tap count at the given rate (59 @ 44.1 kHz, 64 @ 48, 128 @ 96).
     */
    static int modelDelaySamples(int sampleRate);
    /** True when the design runs the frequency-domain (exact ITD) ladder. */
    static bool usesFractionalPath(const XtcStereoConfig& config);
    /** Host latency the configured XTC design adds, without designing it. */
    static int latencySamplesFor(const XtcStereoConfig& config, int sampleRate);

    // Exposed for the experimental completed-matrix filter realisations and
    // their focused tests; faithful design still enters through design().
    static std::vector<double> minimumPhase(
        const std::vector<double>& input,
        XtcAlgorithm algorithm = XtcAlgorithm::Corrected);
    static std::vector<double> fftConvolveTruncate(const std::vector<double>& a,
                                                   const std::vector<double>& b,
                                                   int outputLength,
                                                   bool exactTwiddles = false);

    /**
     * Port of upstream get_xtc_frac() (lib/xtc.c, 1.1.2): the same ladder as
     * getXtc(), evaluated in the frequency domain so the ITD need not be a
     * whole number of samples. modelDelay is added to both outputs.
     */
    static void getXtcFrac(int length, double attenuationDb, double delaySamples,
                           const std::vector<double>& ildFilter, int modelDelay,
                           std::vector<double>& direct, std::vector<double>& cross);

    /**
     * Port of upstream get_xtc_asym_frac() (lib/xtc_asym.c, 1.1.2): one shared
     * direct filter and two distinct cross filters for speakers whose ITD and
     * ILD step differ. With identical sides it reproduces getXtcFrac().
     */
    static void getXtcAsymFrac(int length,
                               double attLeftDb, double attRightDb,
                               double delayLeft, double delayRight,
                               const std::vector<double>& ildMean,
                               const std::vector<double>& ildLeft,
                               const std::vector<double>& ildRight,
                               int modelDelay,
                               std::vector<double>& direct,
                               std::vector<double>& crossLeft,
                               std::vector<double>& crossRight);

private:
    static double degToRad(double degrees);
    static double ildLogEmpirical(double theta, double frequencyHz, double alpha,
                                  double slopeStartHz);
    static double ildDbModel(double frequencyHz, double theta, double alpha,
                             double slopeStartHz);
    static std::vector<double> firwin2(int numTaps, int sampleRate, double theta,
                                       double alpha, double slopeStartHz);
    /** firwin2 -> RMS -> minimum phase -> RMS -> L2, as upstream process(). */
    static std::vector<double> designIldFilter(int numTaps, int sampleRate, double theta,
                                               double alpha, double slopeStartHz,
                                               XtcAlgorithm algorithm);
    static void getXtc(int length,
                       double attenuationDb,
                       int delaySamples,
                       const std::vector<double>& ildFilter,
                       std::vector<double>& direct,
                       std::vector<double>& cross,
                       XtcAlgorithm algorithm);
};

#endif
