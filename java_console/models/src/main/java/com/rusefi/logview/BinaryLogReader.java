package com.rusefi.logview;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

import static com.rusefi.config.generated.VariableRegistryValues.GAUGE_NAME_TIME;

/** Adapts MLG samples to the viewer and autotune replay, with Time in column zero. */
public final class BinaryLogReader {
    static final double SECONDS_PER_TIMESTAMP_STEP = 1e-5;

    private BinaryLogReader() {
    }

    public static CsvLogReader read(InputStream source) throws IOException {
        MlgReader reader = new MlgReader(source);
        int fieldCount = reader.fieldCount();
        int timeField = -1;
        for (int i = 0; i < fieldCount; i++) {
            if (reader.field(i).name.equalsIgnoreCase(GAUGE_NAME_TIME)) {
                timeField = i;
            }
        }
        // [tag:mlg_time_field] Older console logs only carry block timestamps.
        boolean timeFromBlocks = timeField < 0;
        int columns = timeFromBlocks ? fieldCount + 1 : fieldCount;
        String[] names = new String[columns];
        String[] units = new String[columns];
        int[] destination = new int[fieldCount];
        if (timeFromBlocks) {
            names[0] = GAUGE_NAME_TIME;
            units[0] = "s";
        }
        for (int i = 0, next = 1; i < fieldCount; i++) {
            int output = i == timeField ? 0 : next++;
            destination[i] = output;
            names[output] = reader.field(i).name;
            units[output] = reader.field(i).unit;
        }

        List<double[]> rows = new ArrayList<>();
        int previousTimestamp = -1;
        long timestampSteps = 0;
        double[] values = new double[fieldCount];
        while (reader.readRow(values)) {
            double[] row = new double[columns];
            for (int i = 0; i < fieldCount; i++) {
                row[destination[i]] = values[i];
            }
            if (timeFromBlocks) {
                if (previousTimestamp >= 0) {
                    timestampSteps += timestampStep(previousTimestamp, reader.timestamp());
                }
                previousTimestamp = reader.timestamp();
                row[0] = timestampSteps * SECONDS_PER_TIMESTAMP_STEP;
            }
            rows.add(row);
        }
        return CsvLogReader.fromRows(names, units, rows);
    }

    /** A pause longer than 655.36 ms cannot be distinguished from a shorter one. */
    static int timestampStep(int previous, int current) {
        return (current - previous) & 0xffff;
    }
}
