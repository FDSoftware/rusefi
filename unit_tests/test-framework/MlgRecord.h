#ifndef RECORD_H
#define RECORD_H

#include <string>
#include <fstream> // For std::ifstream
#include <stdexcept> // For std::runtime_error
#include <iostream>  // For std::cerr
#include "MlgDataType.h" // Include the MlgDataType enum

extern int32_t readSwappedInt(std::ifstream* ifs);
extern uint32_t readSwappedUnsignedInt(std::ifstream* ifs);
extern int64_t readSwappedLong(std::ifstream* ifs);
extern float readSwappedFloat(std::ifstream* ifs);
extern int16_t readSwappedShort(std::ifstream* ifs);
extern int8_t readByte(std::ifstream* ifs);

class Record {
private:
    std::string fieldName;
    MlgDataType type;
    float scale;
    float translation;

public:
    Record(const std::string& fieldNameParam, MlgDataType typeParam, float scaleParam, float translationParam)
        : fieldName(fieldNameParam), type(typeParam), scale(scaleParam), translation(translationParam) {}

    const std::string& getFieldName() const { return fieldName; }

    float read(std::ifstream& ifs) {
        // Preserve all 32 raw bits until the transformed snapshot is rounded.
        double value;

        switch (type) {
            case MlgDataType::MLG_DATA_S8:
                value = readByte(&ifs);
                break;
            case MlgDataType::MLG_DATA_U8:
                value = static_cast<uint8_t>(readByte(&ifs));
                break;
            case MlgDataType::MLG_DATA_S16:
                value = readSwappedShort(&ifs);
                break;
            case MlgDataType::MLG_DATA_U16:
                value = static_cast<uint16_t>(readSwappedShort(&ifs));
                break;
            case MlgDataType::MLG_DATA_S32:
                value = readSwappedInt(&ifs);
                break;
            case MlgDataType::MLG_DATA_U32:
                value = readSwappedUnsignedInt(&ifs);
                break;
            case MlgDataType::MLG_DATA_FLOAT:
                value = readSwappedFloat(&ifs);
                break;
            case MlgDataType::MLG_DATA_S64:
                value = static_cast<double>(readSwappedLong(&ifs));
                break;
            default:
                std::cerr << "Unsupported MLG data type: " << static_cast<int>(type) << std::endl;
                throw std::runtime_error("Unsupported MLG data type");
        }
        // [tag:live_data_output_scale] MLG translation is applied before its multiplier.
        return static_cast<float>((value + translation) * scale);
    }
};

#endif // RECORD_H
