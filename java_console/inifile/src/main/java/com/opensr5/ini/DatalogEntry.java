package com.opensr5.ini;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Channel identifier and display label from an INI {@code [Datalog]} entry. */
public final class DatalogEntry {
    private static final Pattern FIXED = Pattern.compile("%[-+ 0#]*\\d*\\.(\\d+)f");
    private static final Pattern INTEGER = Pattern.compile("%[-+ 0#]*\\d*d");
    private final String channel;
    private final String label;
    private final String format;

    public DatalogEntry(String channel, String label) {
        this(channel, label, null);
    }

    public DatalogEntry(String channel, String label, String format) {
        this.channel = channel;
        this.label = label;
        this.format = format;
    }

    public String getChannel() {
        return channel;
    }

    public String getLabel() {
        return label;
    }

    public String getFormat() {
        return format;
    }

    /** Precision from a TS fixed-decimal format; integers use zero and unrecognized formats use two. */
    public int getPrecision() {
        if (format == null) {
            return 2;
        }
        Matcher matcher = FIXED.matcher(format);
        if (!matcher.matches()) {
            return INTEGER.matcher(format).matches() ? 0 : 2;
        }
        try {
            return Math.min(12, Integer.parseInt(matcher.group(1)));
        } catch (NumberFormatException e) {
            return 2;
        }
    }
}
