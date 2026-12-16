#include "media/access_unit.h"

#include "media/nal_unit.h"

void groupNalsIntoAccessUnits(VideoCodec codec, const std::vector<NalView> &nals,
                              std::vector<AccessUnit> &outputUnits) {
    AccessUnit pendingUnit;
    for (const NalView &nal : nals) {
        const int nalType = getNalType(codec, nal.data);
        pendingUnit.nalUnits.emplace_back(nal.data, nal.data + nal.sizeBytes);
        if (!isVclNal(codec, nalType)) {
            continue; // SEI/SPS/PPS：攒着，跟下一个 slice 进同一帧
        }
        pendingUnit.isKeyFrame = isKeyFrameNal(codec, nalType);
        outputUnits.push_back(std::move(pendingUnit));
        pendingUnit = AccessUnit{};
    }
}
