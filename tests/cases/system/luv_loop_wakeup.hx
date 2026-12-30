import eval.luv.Loop;

class Main {
    static function main() {
        var events = sys.thread.Thread.current().events;
        var loop:Loop = events;
        var n = 0;
        events.promise();
        Sys.println([loop.alive(), loop.run(NOWAIT), n]);
        var id = events.repeat(() -> n += 10, 1000);
        Sys.println([loop.alive(), loop.run(ONCE), n]);
        events.cancel(id);
        Sys.println([loop.alive(), loop.run(NOWAIT), n]);
        events.runPromised(() -> ++n);
        Sys.println([loop.alive(), loop.run(NOWAIT), n]);
    }
}
