package com.rusefi.mcp;

import com.rusefi.logview.MlgReader;

import java.io.BufferedInputStream;
import java.io.BufferedReader;
import java.io.BufferedWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Locale;

/**
 * Host-side MLVLG v2 / text TunerStudio MSL converter.
 * CSV columns follow unit_tests/test-framework/msl_to_csv.cpp (logged fields only).
 */
public final class MslToCsv {
    private MslToCsv() { }

    public static final class Result {
        public final Path path;
        public final String inputFormat;
        public final long recordCount;
        public final int fieldCount;

        private Result(Path path, String inputFormat, long recordCount, int fieldCount) {
            this.path = path;
            this.inputFormat = inputFormat;
            this.recordCount = recordCount;
            this.fieldCount = fieldCount;
        }
    }

    public static Path defaultOutput(Path input) {
        String name = input.getFileName().toString();
        int dot = name.lastIndexOf('.');
        return input.resolveSibling((dot > 0 ? name.substring(0, dot) : name) + ".csv");
    }

    /** Streams input and publishes CSV only after successful conversion; never overwrites a file. */
    public static Result convert(Path input, Path output) throws IOException {
        Path target = output.toAbsolutePath().normalize();
        if (input.toAbsolutePath().normalize().equals(target) || Files.exists(target)) {
            throw new IOException("Output already exists or is the input file: " + target);
        }
        Path temporary = Files.createTempFile(target.getParent(), ".msl-to-csv-", ".tmp");
        try {
            Result result;
            try (BufferedInputStream in = new BufferedInputStream(Files.newInputStream(input));
                 BufferedWriter out = Files.newBufferedWriter(temporary, StandardCharsets.UTF_8)) {
                in.mark(5);
                byte[] magic = new byte[5];
                int count = 0;
                int next;
                while (count < magic.length && (next = in.read()) != -1) {
                    magic[count++] = (byte) next;
                }
                in.reset();
                boolean binary = count == 5 && "MLVLG".equals(new String(magic, StandardCharsets.US_ASCII));
                result = binary ? convertBinary(in, out, target) : convertText(in, out, target);
            }
            Files.move(temporary, target);
            return result;
        } finally {
            Files.deleteIfExists(temporary);
        }
    }

    private static Result convertBinary(InputStream source, BufferedWriter out, Path target) throws IOException {
        MlgReader reader = new MlgReader(source);
        int fieldCount = reader.fieldCount();
        String[] headings = new String[fieldCount];
        for (int i = 0; i < fieldCount; i++) {
            MlgReader.Field field = reader.field(i);
            headings[i] = heading(field.name, field.unit);
        }
        writeRow(out, headings);
        double[] values = new double[fieldCount];
        String[] row = new String[fieldCount];
        long records = 0;
        while (reader.readRow(values)) {
            for (int i = 0; i < fieldCount; i++) {
                row[i] = Double.isNaN(values[i]) ? "" :
                        String.format(Locale.ROOT, "%." + reader.field(i).digits + "f", values[i]);
            }
            writeRow(out, row);
            records++;
        }
        return new Result(target, "mlg", records, fieldCount);
    }

    private static Result convertText(InputStream source, BufferedWriter out, Path target) throws IOException {
        BufferedReader in = new BufferedReader(new InputStreamReader(source, StandardCharsets.UTF_8));
        String line;
        String[] names = null;
        while ((line = in.readLine()) != null) {
            if (line.startsWith("\uFEFF")) {
                line = line.substring(1);
            }
            if (!line.isEmpty() && !line.startsWith("\"") && !line.startsWith("#") && line.contains("\t")) {
                names = line.split("\t", -1);
                break;
            }
        }
        if (names == null) {
            throw new IOException("No field header found in text MSL");
        }
        line = in.readLine();
        if (line == null) {
            throw new IOException("Missing text MSL units row");
        }
        String[] units = line.split("\t", -1);
        if (units.length != names.length) {
            throw new IOException("Text MSL units count does not match fields");
        }
        for (int i = 0; i < names.length; i++) {
            names[i] = heading(names[i], units[i]);
        }
        writeRow(out, names);
        long records = 0;
        while ((line = in.readLine()) != null) {
            if (line.isEmpty()) {
                continue;
            }
            String[] row = line.split("\t", -1);
            if (row.length != names.length) {
                throw new IOException("Text MSL field count mismatch at record " + records);
            }
            writeRow(out, row);
            records++;
        }
        return new Result(target, "msl", records, names.length);
    }

    private static String heading(String name, String units) {
        return units.isEmpty() ? name : name + " (" + units + ")";
    }

    private static void writeRow(BufferedWriter out, String[] cells) throws IOException {
        for (int i = 0; i < cells.length; i++) {
            if (i > 0) {
                out.write(',');
            }
            String cell = cells[i];
            if (cell.contains(",") || cell.contains("\"") || cell.contains("\r") || cell.contains("\n")) {
                out.write('"');
                out.write(cell.replace("\"", "\"\""));
                out.write('"');
            } else {
                out.write(cell);
            }
        }
        out.write('\n');
    }

    public static void main(String[] args) throws IOException {
        if (args.length < 1 || args.length > 2) {
            throw new IllegalArgumentException("Usage: MslToCsv input.mlg|input.msl [output.csv]");
        }
        Path input = Paths.get(args[0]);
        Result result = convert(input, args.length == 2 ? Paths.get(args[1]) : defaultOutput(input));
        System.out.println("Written " + result.recordCount + " records, " + result.fieldCount + " fields to " + result.path);
    }
}
