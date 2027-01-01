package com.rusefi.logview;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Streaming MLVLG v2 decoder. The caller owns the input stream. */
public final class MlgReader {
    private static final int HEADER_SIZE = 24;
    private static final int FIELD_SIZE = 89;
    private final DataInputStream in;
    private final Field[] fields;
    private final ByteBuffer payload;
    private int timestamp;
    private long records;
    private boolean previousBlockAllZero;

    public MlgReader(InputStream source) throws IOException {
        in = new DataInputStream(source);
        byte[] header = new byte[HEADER_SIZE];
        in.readFully(header);
        ByteBuffer metadata = ByteBuffer.wrap(header);
        if (!"MLVLG\0".equals(new String(header, 0, 6, StandardCharsets.US_ASCII))
                || metadata.getShort(6) != 2) {
            throw new IOException("Only MLVLG version 2 logs are supported");
        }

        long infoBegin = Integer.toUnsignedLong(metadata.getInt(12));
        long dataBegin = Integer.toUnsignedLong(metadata.getInt(16));
        int recordLength = Short.toUnsignedInt(metadata.getShort(20));
        int fieldCount = Short.toUnsignedInt(metadata.getShort(22));
        long descriptorEnd = HEADER_SIZE + (long) FIELD_SIZE * fieldCount;
        // SD logs omit the optional information block and set its offset to zero.
        if (fieldCount == 0 || dataBegin < descriptorEnd ||
                (infoBegin != 0 && (infoBegin < descriptorEnd || infoBegin > dataBegin))) {
            throw new IOException("Invalid binary log header offsets");
        }

        fields = new Field[fieldCount];
        int payloadSize = 0;
        for (int i = 0; i < fieldCount; i++) {
            byte[] descriptor = new byte[FIELD_SIZE];
            in.readFully(descriptor);
            fields[i] = new Field(descriptor);
            payloadSize += fields[i].size;
        }
        if (payloadSize != recordLength) {
            throw new IOException("Binary log record length " + recordLength + " does not match its fields (" + payloadSize + ")");
        }
        payload = ByteBuffer.allocate(recordLength);
        byte[] discard = new byte[8192];
        long remaining = dataBegin - descriptorEnd;
        while (remaining > 0) {
            int length = (int) Math.min(remaining, discard.length);
            in.readFully(discard, 0, length);
            remaining -= length;
        }
    }

    public int fieldCount() { return fields.length; }
    public Field field(int index) { return fields[index]; }

    /** Raw 16-bit timestamp of the last data block, in 10 us steps. */
    public int timestamp() { return timestamp; }

    /** Read the next numeric sample in descriptor order, skipping complete marker blocks. */
    public boolean readRow(double[] row) throws IOException {
        if (row.length != fields.length) {
            throw new IllegalArgumentException("Expected " + fields.length + " columns");
        }
        int blockType;
        while ((blockType = in.read()) == 1) {
            // Marker: type (already consumed), counter, timestamp and 50-byte comment.
            in.readFully(new byte[53]);
            previousBlockAllZero = false;
        }
        if (blockType == -1) {
            return false;
        }
        if (blockType != 0) {
            throw new IOException("Unsupported binary log block type " + blockType);
        }
        int counter = in.readUnsignedByte();
        timestamp = in.readUnsignedShort();
        in.readFully(payload.array());
        int checksum = in.readUnsignedByte();
        int sum = 0;
        for (byte value : payload.array()) {
            sum += value & 0xff;
        }
        if ((sum & 0xff) != checksum) {
            throw new IOException("Binary log checksum mismatch at record " + records);
        }
        // An interrupted preallocated SD file may end with zeros that pass the checksum.
        // Zero measurements are valid, but consecutive all-zero blocks repeat the counter.
        boolean allZero = counter == 0 && timestamp == 0 && sum == 0;
        if (allZero && previousBlockAllZero) {
            throw new IOException("Repeated zero blocks at record " + records + ": possible unwritten SD tail");
        }
        previousBlockAllZero = allZero;
        payload.rewind();
        for (int i = 0; i < fields.length; i++) {
            row[i] = fields[i].read(payload);
        }
        records++;
        return true;
    }

    private static String cString(byte[] source, int offset, int length) {
        int end = offset;
        while (end < offset + length && source[end] != 0) {
            end++;
        }
        return new String(source, offset, end - offset, StandardCharsets.US_ASCII);
    }

    public static final class Field {
        private final int type;
        private final int size;
        public final String name;
        public final String unit;
        public final int digits;
        private final float scale;
        private final float transform;

        Field(byte[] descriptor) throws IOException {
            type = descriptor[0] & 0xff;
            switch (type) {
                case 0: case 1: size = 1; break;
                case 2: case 3: size = 2; break;
                case 4: case 5: case 7: size = 4; break;
                case 6: size = 8; break;
                default: throw new IOException("Unsupported binary log field type " + type);
            }
            name = cString(descriptor, 1, 34);
            unit = cString(descriptor, 35, 10);
            ByteBuffer attributes = ByteBuffer.wrap(descriptor);
            scale = attributes.getFloat(46);
            transform = attributes.getFloat(50);
            digits = Math.max(0, Math.min(12, descriptor[54]));
            if (!Float.isFinite(scale) || !Float.isFinite(transform)) {
                throw new IOException("Invalid binary log scale for " + name);
            }
        }

        double read(ByteBuffer values) {
            double raw;
            switch (type) {
                case 0: raw = values.get() & 0xff; break;
                case 1: raw = values.get(); break;
                case 2: raw = values.getShort() & 0xffff; break;
                case 3: raw = values.getShort(); break;
                case 4: raw = Integer.toUnsignedLong(values.getInt()); break;
                case 5: raw = values.getInt(); break;
                case 6: raw = values.getLong(); break;
                case 7: raw = values.getFloat(); break;
                default: throw new IllegalStateException("Unsupported binary log field type " + type);
            }
            return (raw + transform) * scale;
        }
    }
}
