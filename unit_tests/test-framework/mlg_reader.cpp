/*
 * mlg_reader.cpp
 *
 */

#include <iostream>
#include <fstream>
#include <cstdint> // For fixed-width integer types like int32_t
#include <stdexcept> // For std::runtime_error
#include <chrono>    // For time-related operations
#include <ctime>     // For std::put_time and std::localtime
#include <cstring>
#include "mlg_reader.h"
#define FIXED_HEADER_SIZE 24

int readSwappedInt(std::ifstream *ifs) {
	uint32_t bits = readSwappedUnsignedInt(ifs);
	int32_t value;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

int64_t readSwappedLong(std::ifstream *ifs) {
	uint8_t bytes[8];
	if (!ifs->read(reinterpret_cast<char*>(bytes), sizeof(bytes))) {
		throw std::runtime_error("Error reading value");
	}
	uint64_t bits = 0;
	for (uint8_t byte : bytes) {
		bits = (bits << 8) | byte;
	}
	int64_t value;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

uint32_t readSwappedUnsignedInt(std::ifstream *ifs) {
	uint8_t bytes[4];
	if (!ifs->read(reinterpret_cast<char*>(bytes), sizeof(bytes))) {
		throw std::runtime_error("Error reading value");
	}
	return (static_cast<uint32_t>(bytes[0]) << 24)
			| (static_cast<uint32_t>(bytes[1]) << 16)
			| (static_cast<uint32_t>(bytes[2]) << 8)
			| static_cast<uint32_t>(bytes[3]);
}

float readSwappedFloat(std::ifstream *ifs) {
	uint32_t bits = readSwappedUnsignedInt(ifs);
	float value;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

int16_t readSwappedShort(std::ifstream *ifs) {
	uint8_t bytes[2];
	if (!ifs->read(reinterpret_cast<char*>(bytes), sizeof(bytes))) {
		throw std::runtime_error("Error reading value");
	}
	uint16_t bits = (static_cast<uint16_t>(bytes[0]) << 8) | bytes[1];
	int16_t value;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

int8_t readByte(std::ifstream *ifs) {
	int8_t value;
	if (!ifs->read(reinterpret_cast<char*>(&value), sizeof(value))) {
		throw std::runtime_error("Error reading value");
	}
	return value;
}

static std::string readFixedSizeString(std::ifstream &ifs, int size) {
	std::string s;
	s.reserve(size); // Pre-allocate memory
	bool terminated = false;
	for (int i = 0; i < size; ++i) {
		char c;
		if (!ifs.read(&c, 1)) {
			throw std::runtime_error(
					"Error reading fixed size string byte "
							+ std::to_string(i));
		}
		if (c == 0) {
			terminated = true;
		}
		if (!terminated) {
			s += c;
		}
	}
	return s;
}

int BinarySensorReader::readRecordsMetadata(std::ifstream &input,
		int numberOfFields) {
	int lineTotalSize = 0;
	for (int i = 0; i < numberOfFields; ++i) {
		int8_t typeCode = readByte(&input);
		std::string fieldName = readFixedSizeString(input, 34);
		std::string units = readFixedSizeString(input, 10);

//		std::cout << "fieldName [" << fieldName << "]" << std::endl;
//		std::cout << "units [" << units << "]" << std::endl;

		/*int8_t style = */readByte(&input);
		float scale = readSwappedFloat(&input);
		float transform = readSwappedFloat(&input);
		/*int8_t digits = */readByte(&input);
		/*category*/readFixedSizeString(input, 34);

		MlgDataType type = findByOrdinal(typeCode);
		lineTotalSize += getRecordSize(type);

		Record *record = new Record(fieldName, type, scale, transform);
		recordByName[fieldName] = record;
		records.emplace_back(record);
	}

	if (afterHeaderCallback) {
		afterHeaderCallback();
	}

	return lineTotalSize;
}

void BinarySensorReader::readLoggerFieldData() {
	/*uint16_t timestamp =*/(void)readSwappedShort(&ifs);

//    std::cout << "Reading for record " << recordCounter << std::endl;

	for (Record *record : records) {
		float value = record->read(ifs);
		currentSnapshot[record->getFieldName()] = value;
	}

	/*uint8_t crc = */(void)readByte(&ifs);

	recordCounter++;
	//logContent.emplace_back(currentSnapshot);
}

std::map<const std::string, float>& BinarySensorReader::readBlock() {
	if (!readNextBlock()) {
		throw std::runtime_error("No data record available");
	}
	return currentSnapshot;
}

bool BinarySensorReader::readNextBlock() {
	while (true) {
		if (ifs.peek() == EOF) {
			return false;
		}
		uint8_t blockType = static_cast<uint8_t>(readByte(&ifs));
		/*uint8_t counter = */(void)readByte(&ifs);

		if (blockType == 0) {
			readLoggerFieldData();
			return true;
		} else if (blockType == 1) {
			char marker[52];
			if (!ifs.read(marker, sizeof(marker))) {
				throw std::runtime_error("Truncated MLG marker");
			}
		} else {
			throw std::runtime_error(
					"Unexpected block type " + std::to_string(blockType));
		}
	}
}

void BinarySensorReader::openMlg(const std::string fileName) {
	ifs.open(fileName, std::ios::binary);

	if (!ifs.is_open()) {
		throw std::runtime_error("Error opening file: " + fileName);
	}

	int header = readSwappedInt(&ifs);

	std::cout << "header " << std::hex << header << std::dec << std::endl;
	if (header != 0x4d4c564c) {
		throw std::runtime_error("header " + std::to_string(header));
	}

	int32_t version = readSwappedInt(&ifs);
	std::cout << "version " << std::hex << version << std::dec << std::endl;
	if (version != 0x47000002) {
		throw std::runtime_error("version " + std::to_string(version));
	}

	int32_t timeStamp = readSwappedInt(&ifs);
	std::cout << "timeStamp " << timeStamp;

	{
		std::time_t ts_seconds = static_cast<std::time_t>(timeStamp);
		std::tm *ptm = std::localtime(&ts_seconds);
		char buffer[32];
		std::strftime(buffer, 32, "%Y-%m-%d %H:%M:%S", ptm);
		std::cout << " " << buffer << std::endl;
	}

	int32_t infoDataState = readSwappedInt(&ifs);
	std::cout << "infoDataState " << std::hex << infoDataState << "/"
			<< std::dec << infoDataState << std::endl;

	int32_t dataBeginIndex = readSwappedInt(&ifs);
	std::cout << "dataBeginIndex " << std::hex << dataBeginIndex << "/"
			<< std::dec << dataBeginIndex << std::endl;

	uint16_t recordLength = readSwappedShort(&ifs);
	uint16_t numberOfFields = readSwappedShort(&ifs);
	std::cout << "numberOfFields=" << numberOfFields << std::endl;

	int fieldsHeaderAreaSize = 89 * numberOfFields;
	std::cout << "fields area size " << fieldsHeaderAreaSize
			<< ", recordLength=" << recordLength << std::endl;

	int infoBlockExpectedSize = dataBeginIndex - FIXED_HEADER_SIZE
			- fieldsHeaderAreaSize;
	bool isInfoBlockExpected = infoBlockExpectedSize > 0;
	if (isInfoBlockExpected) {
		std::cout << "Expecting infoBlock " << infoBlockExpectedSize
				<< std::endl;
	}

	readRecordsMetadata(ifs, numberOfFields);

	if (isInfoBlockExpected) {

		std::string infoBlock = readFixedSizeString(ifs, infoBlockExpectedSize);
		std::cout << "Skipping infoBlock length=" << infoBlock.length()
				<< std::endl;
		int sizeValidation = dataBeginIndex - infoBlock.length()
				- fieldsHeaderAreaSize - FIXED_HEADER_SIZE - 1;

		if (sizeValidation != 0)
			throw std::runtime_error(
					"Size validation failed by "
							+ std::to_string(sizeValidation));
	}
}

void BinarySensorReader::readMlg(mlg_logline_callback_t callback) {
	while (readNextBlock()) {
		callback(currentSnapshot);
	}

	std::cout << "Got " << recordCounter << " record(s)" << std::endl;

	ifs.close();
}

bool BinarySensorReader::eof() {
	return (ifs.peek() == EOF);
}
