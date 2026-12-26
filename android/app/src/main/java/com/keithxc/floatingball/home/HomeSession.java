package com.keithxc.floatingball.home;

/** Main-thread UI session and cross-thread load cancellation boundary. */
final class HomeSession {
    private volatile long generation;
    private volatile boolean destroyed;
    private String renderedQuery;
    long beginLoad() { renderedQuery = null; return ++generation; }
    boolean accepts(long token) { return !destroyed && token == generation; }
    void destroy() { destroyed = true; generation++; renderedQuery = null; }
    boolean active(boolean top, boolean focus) { return !destroyed && top && focus; }
    void rendered(String query, boolean loaded, boolean empty) {
        renderedQuery = loaded && empty && !query.isEmpty() ? query : null;
    }
    boolean canSearch(String query) { return !destroyed && query.equals(renderedQuery); }
}
