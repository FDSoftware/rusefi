#include "pch.h"

#include "binary_mlg_logging.h"
#include "mlg_field.h"
#include "mlg_reader.h"
#include "rtc_helper.h"
#include "msl_to_csv.h"
#include "unit_test_logger.h"
#include "value_lookup.h"

#include <filesystem>
#include <fstream>
#include <cstring>
#include <set>
#include <string>
#include <vector>

// [tag:mlg_open_issue_reproductions] #10390 regression tests and characterizations
// of remaining SD logging limitations.
namespace {

class CaptureWriter : public Writer {
public:
	std::string bytes;
	size_t write(const char* buffer, size_t count) override {
		bytes.append(buffer, count);
		return count;
	}
	size_t flush() override { return 0; }
};

uint32_t readUnsignedBE(const char* bytes, size_t size) {
	uint32_t value = 0;
	for (size_t i = 0; i < size; i++) {
		value = (value << 8) | static_cast<unsigned char>(bytes[i]);
	}
	return value;
}

void putUnsignedBE(std::string& bytes, size_t offset, uint32_t value, size_t size) {
	for (size_t i = 0; i < size; i++) {
		bytes[offset + size - 1 - i] = static_cast<char>(value & 0xff);
		value >>= 8;
	}
}

struct EncodedField {
	uint8_t type;
	const char* name;
	std::vector<uint8_t> sample;
	float scale = 1;
	float transform = 0;
};

std::filesystem::path fixturePath() {
	std::filesystem::create_directories(TEST_RESULTS_DIR);
	const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
	return std::filesystem::path(TEST_RESULTS_DIR) / (std::string(info->test_case_name())
		+ "_" + info->name() + ".mlg");
}

void writeFixture(const std::filesystem::path& path, const std::vector<EncodedField>& fields,
		bool marker = false, bool trailingMarker = false) {
	// Encode independently of Field, MlgDataType and either reader's size table.
	std::string payload;
	for (const auto& field : fields) {
		for (uint8_t byte : field.sample) {
			payload.push_back(static_cast<char>(byte));
		}
	}
	std::string bytes(24, '\0');
	bytes.replace(0, 5, "MLVLG");
	bytes[7] = 2;
	putUnsignedBE(bytes, 16, 24 + 89 * fields.size(), 4);
	putUnsignedBE(bytes, 20, payload.size(), 2);
	putUnsignedBE(bytes, 22, fields.size(), 2);
	for (const auto& field : fields) {
		std::string descriptor(89, '\0');
		descriptor[0] = field.type;
		descriptor.replace(1, strlen(field.name), field.name);
		uint32_t scaleBits;
		uint32_t transformBits;
		std::memcpy(&scaleBits, &field.scale, sizeof(scaleBits));
		std::memcpy(&transformBits, &field.transform, sizeof(transformBits));
		putUnsignedBE(descriptor, 46, scaleBits, 4);
		putUnsignedBE(descriptor, 50, transformBits, 4);
		descriptor[54] = field.type == 7 ? 1 : 0;
		bytes += descriptor;
	}
	uint8_t checksum = 0;
	for (unsigned char byte : payload) {
		checksum += byte;
	}
	for (int i = 0; i < 2; i++) {
		if (marker && i == 0) {
			std::string block(54, '\0');
			block[0] = 1;
			block[1] = 0x7f;
			block.replace(4, 8, "marker: ");
			bytes += block;
		}
		bytes.append(4, '\0');
		bytes[bytes.size() - 3] = i;
		bytes += payload;
		bytes.push_back(static_cast<char>(checksum));
	}
	if (trailingMarker) {
		std::string block(54, '\0');
		block[0] = 1;
		block.replace(4, 8, "marker: ");
		bytes += block;
	}
	std::ofstream file(path, std::ios::binary);
	ASSERT_TRUE(file.is_open());
	file.write(bytes.data(), bytes.size());
	file.close();
	ASSERT_TRUE(file.good());
}

void expectCsv(const std::filesystem::path& path, const char* expectedHeader, const char* expectedRow) {
	const std::string csvPath = path.string() + ".csv";
	ASSERT_TRUE(convertMslToCsv(path.string().c_str(), csvPath.c_str()));
	std::ifstream csv(csvPath);
	std::string line;
	ASSERT_TRUE(static_cast<bool>(std::getline(csv, line)));
	EXPECT_EQ(expectedHeader, line);
	for (int i = 0; i < 2; i++) {
		ASSERT_TRUE(static_cast<bool>(std::getline(csv, line)));
		EXPECT_EQ(expectedRow, line);
	}
	EXPECT_FALSE(static_cast<bool>(std::getline(csv, line)));
}

} // namespace

TEST(MlgOpenIssues, SdHeaderCaptureTimestampOnRotation) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	// #10390: sample the RTC at each rotation, independently of RTC telemetry.
	engine->outputChannels.rtcUnixEpochTime = 42;
	const struct { efidatetime_t utc; uint32_t epoch; } samples[] = {
		{{}, 0}, {{2023, 2, 29}, 0}, {{2024, 4, 31}, 0},
		{{2024, 0, 1}, 0}, {{2024, 13, 1}, 0}, {{2024, 1, 0}, 0},
		{{2015, 12, 31}, 0}, {{2031, 1, 1}, 0},
		{{2024, 2, 29, 24}, 0}, {{2024, 2, 29, 0, 60}, 0}, {{2024, 2, 29, 0, 0, 60}, 0},
		{{2024, 2, 29}, 1709164800u}, {{2024, 2, 29, 0, 1, 0}, 1709164860u},
		{{2026, 8, 13, 15, 34, 56}, 1786635296u},
	};
	for (const auto& sample : samples) {
		SCOPED_TRACE(sample.epoch);
		testRtcDateTime = sample.utc;
		MLG::resetFileLogging();
		CaptureWriter header;
		MLG::writeSdLogLine(header);
		testRtcDateTime = {};
		MLG::resetFileLogging();
		ASSERT_GE(header.bytes.size(), 24u);
		EXPECT_EQ(sample.epoch, readUnsignedBE(header.bytes.data() + 8, 4));
	}
}

TEST(MlgOpenIssues, SdHeaderWithoutRtcIgnoresTelemetry) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	// A stale sample cannot establish the time of file creation.
	for (uint32_t epoch : {0u, 1710000000u, 1710000060u}) {
		SCOPED_TRACE(epoch);
		engine->outputChannels.rtcUnixEpochTime = epoch;
		CaptureWriter header;
		MLG::writeFileHeader(header);
		ASSERT_GE(header.bytes.size(), 24u);
		EXPECT_EQ(0u, readUnsignedBE(header.bytes.data() + 8, 4));
		CaptureWriter record;
		MLG::writeSdBlock(record);
		size_t offset = 4;
		int matches = 0;
		MLG::forEachField([&](const MLG::Entries::Field& field) {
			if (std::string(field.getName()) == "rtcUnixEpochTime") {
				matches++;
				ASSERT_EQ(4u, field.getSize());
				ASSERT_LE(offset + 4, record.bytes.size());
				EXPECT_EQ(epoch, readUnsignedBE(record.bytes.data() + offset, 4));
			}
			offset += field.getSize();
		});
		EXPECT_EQ(1, matches);
	}
}

TEST(MlgOpenIssues, SdHeaderHasNoStartingTuneBlock) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	CaptureWriter header;
	MLG::writeFileHeader(header);
	ASSERT_GE(header.bytes.size(), 24u);
	// Issue 10 is a feature-parity decision: currently there is no information
	// block or space for an embedded tune between descriptors and the first row.
	EXPECT_EQ(0u, readUnsignedBE(header.bytes.data() + 12, 4));
	size_t dataOffset = readUnsignedBE(header.bytes.data() + 16, 4);
	size_t fieldCount = readUnsignedBE(header.bytes.data() + 22, 2);
	EXPECT_GT(fieldCount, 0u);
	EXPECT_EQ(24 + 89 * fieldCount, dataOffset);
	EXPECT_EQ(header.bytes.size(), dataOffset);
}

TEST(MlgOpenIssues, SdIncludesLtftAndMisfireFields) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	CaptureWriter header;
	MLG::writeFileHeader(header);
	ASSERT_GE(header.bytes.size(), 24u);
	size_t fieldCount = readUnsignedBE(header.bytes.data() + 22, 2);
	ASSERT_GE(header.bytes.size(), 24 + 89 * fieldCount);
	std::set<std::string> names;
	for (size_t i = 0; i < fieldCount; i++) {
		std::string name = header.bytes.substr(24 + 89 * i + 1, 34);
		names.insert(name.substr(0, name.find('\0')));
	}
	EXPECT_EQ(1u, names.count("STFT: Bank 1"));
	EXPECT_EQ(1u, names.count("STFT: Bank 2"));
	// LTFT source wiring exposes both bank corrections and the learning counter.
	for (const char* present : {"LTFT: Bank 1", "LTFT: Bank 2", "LTFT: learning: hits"}) {
		EXPECT_EQ(1u, names.count(present)) << present;
	}
	// Mockable module fields are available in host logs as well as firmware.
	for (const char* present : {"Misfire: total count", "Misfire: EMA baseline"}) {
		EXPECT_EQ(1u, names.count(present)) << present;
	}
}

TEST(MlgOpenIssues, LuaIncludesLtftCounterButOmitsIteratedTrims) {
	EngineTestHelper eth(engine_type_e::TEST_ENGINE);
	engine->module<LongTermFuelTrim>()->ltftCntHit = 42;
	engine->module<LongTermFuelTrim>()->ltftCorrection[0] = 1.05f;
	engine->engineState.stftCorrection[0] = 0.95f;
	engine->module<MisfireController>().unmock().misfireEmaUs = 1250;
	EXPECT_NEAR(1.25f, getOutputValueByName("misfireEmaUs"), 0.00001f);
	EXPECT_FLOAT_EQ(42.0f, getOutputValueByName("ltftCntHit"));
	// Issue 6: iterated LTFT and STFT arrays are still excluded from Lua lookup.
	for (const char* missing : {"ltftCorrection1", "ltftCorrection2",
		"stftCorrection1", "stftCorrection2"}) {
		EXPECT_FLOAT_EQ(static_cast<float>(EFI_ERROR_CODE), getOutputValueByName(missing)) << missing;
	}
}

TEST(MlgOpenIssues, LegacyReaderPreservesIntegerSignedness) {
	const auto path = fixturePath();
	const auto rawPath = path.string() + ".raw";
	{
		std::ofstream raw(rawPath, std::ios::binary);
		raw.write("\x80\x00\x00\x01", 4);
	}
	std::ifstream raw(rawPath, std::ios::binary);
	ASSERT_TRUE(raw.is_open());
	EXPECT_EQ(0x80000001u, readSwappedUnsignedInt(&raw));
	writeFixture(path, {
		{0, "u8", {0xc8}},                          // 200
		{1, "s8", {0xf6}},                          // -10
		{2, "u16", {0xea, 0x60}},                   // 60000
		{3, "s16", {0xfb, 0x2e}},                   // -1234
		{4, "u32", {0x80, 0x00, 0x00, 0x00}},       // 2147483648
		{5, "s32", {0xff, 0xff, 0xff, 0x00}},       // -256
		{7, "float", {0x3f, 0xc0, 0x00, 0x00}},     // 1.5 (control)
	});
	BinarySensorReader reader;
	reader.openMlg(path.string());
	for (int i = 0; i < 2; i++) {
		const auto& values = reader.readBlock();
		EXPECT_FLOAT_EQ(200, values.at("u8"));
		EXPECT_FLOAT_EQ(-10, values.at("s8"));
		EXPECT_FLOAT_EQ(60000, values.at("u16"));
		EXPECT_FLOAT_EQ(-1234, values.at("s16"));
		EXPECT_FLOAT_EQ(2147483648.0f, values.at("u32"));
		EXPECT_FLOAT_EQ(-256, values.at("s32"));
		EXPECT_FLOAT_EQ(1.5f, values.at("float"));
	}
	EXPECT_TRUE(reader.eof());
	// The separate converter proves the fixture contains the intended values.
	expectCsv(path, "u8,s8,u16,s16,u32,s32,float", "200,-10,60000,-1234,2147483648,-256,1.5");
}

TEST(MlgOpenIssues, LegacyReaderTranslatesBeforeRoundingToSnapshotPrecision) {
	const auto path = fixturePath();
	writeFixture(path, {
		{4, "offset", {0x80, 0x00, 0x00, 0x01}, 0.5f, -2147483648.0f},
	});
	BinarySensorReader reader;
	reader.openMlg(path.string());
	// #10390: converting the raw U32 to float loses the low bit before translation.
	EXPECT_FLOAT_EQ(0.5f, reader.readBlock().at("offset"));
}

TEST(MlgOpenIssues, LegacyReaderReadsInt64AndPreservesAlignment) {
	const auto path = fixturePath();
	writeFixture(path, {
		{6, "s64", {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x80}}, // -128
		{0, "sentinel", {42}},
	});
	BinarySensorReader reader;
	reader.openMlg(path.string());
	const auto& values = reader.readBlock();
	EXPECT_FLOAT_EQ(-128, values.at("s64"));
	EXPECT_FLOAT_EQ(42, values.at("sentinel"));
	const auto& second = reader.readBlock();
	EXPECT_FLOAT_EQ(-128, second.at("s64"));
	EXPECT_FLOAT_EQ(42, second.at("sentinel"));
	EXPECT_TRUE(reader.eof());
	expectCsv(path, "s64,sentinel", "-128,42");
}

TEST(MlgOpenIssues, LegacyReaderAppliesTransformThenScaleAndSkips54ByteMarker) {
	const auto path = fixturePath();
	writeFixture(path, {
		{7, "converted", {0x3f, 0xc0, 0x00, 0x00}, 100, -1}, // (1.5 - 1) * 100
		{6, "s64", {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x80}},
	}, true);
	BinarySensorReader reader;
	reader.openMlg(path.string());
	for (int i = 0; i < 2; i++) {
		const auto& values = reader.readBlock();
		EXPECT_FLOAT_EQ(50, values.at("converted"));
		EXPECT_FLOAT_EQ(-128, values.at("s64"));
	}
	EXPECT_TRUE(reader.eof());
}

TEST(MlgOpenIssues, LegacyReaderStopsAfterCompleteTrailingMarker) {
	const auto path = fixturePath();
	writeFixture(path, {{0, "sample", {42}}}, false, true);
	BinarySensorReader reader;
	reader.openMlg(path.string());
	int rows = 0;
	reader.readMlg([&](std::map<const std::string, float>& values) {
		rows++;
		EXPECT_FLOAT_EQ(42, values.at("sample"));
	});
	EXPECT_EQ(2, rows);
	EXPECT_TRUE(reader.eof());
}

TEST(MlgOpenIssues, LegacyReaderRejectsTruncatedTrailingMarker) {
	const auto path = fixturePath();
	writeFixture(path, {{0, "sample", {42}}}, false, true);
	std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1);
	BinarySensorReader reader;
	reader.openMlg(path.string());
	EXPECT_THROW(reader.readMlg([](std::map<const std::string, float>&) {}),
		std::runtime_error);
}
