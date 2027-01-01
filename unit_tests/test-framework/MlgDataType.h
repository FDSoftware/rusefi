/*
 * MlgDataType.h
 */

#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

enum class MlgDataType : int8_t {
    MLG_DATA_U8 = 0,
    MLG_DATA_S8 = 1,
    MLG_DATA_U16 = 2,
    MLG_DATA_S16 = 3,
    MLG_DATA_U32 = 4,
    MLG_DATA_S32 = 5,
    MLG_DATA_S64 = 6,
    MLG_DATA_FLOAT = 7,
};

// Helper function to get record size based on type
inline int getRecordSize(MlgDataType type) {
    switch (type) {
        case MlgDataType::MLG_DATA_S8:
        case MlgDataType::MLG_DATA_U8:
            return 1;
        case MlgDataType::MLG_DATA_S16:
        case MlgDataType::MLG_DATA_U16:
            return 2;
        case MlgDataType::MLG_DATA_S32:
        case MlgDataType::MLG_DATA_U32:
        case MlgDataType::MLG_DATA_FLOAT:
            return 4;
        case MlgDataType::MLG_DATA_S64:
            return 8;
        default:
            return 0; // Or throw an error for unknown types
    }
}

inline MlgDataType findByOrdinal(int8_t ordinal) {
    switch (ordinal) {
        case 0: return MlgDataType::MLG_DATA_U8;
        case 1: return MlgDataType::MLG_DATA_S8;
        case 2: return MlgDataType::MLG_DATA_U16;
        case 3: return MlgDataType::MLG_DATA_S16;
        case 4: return MlgDataType::MLG_DATA_U32;
        case 5: return MlgDataType::MLG_DATA_S32;
        case 6: return MlgDataType::MLG_DATA_S64;
        case 7: return MlgDataType::MLG_DATA_FLOAT;
        default:
            throw std::runtime_error("Unknown MlgDataType ordinal: " + std::to_string(ordinal));
    }
}
