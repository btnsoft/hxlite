import eval.luv.Loop;

class Main {
    static function main() {
        var events = sys.thread.Thread.current().events;
        var loop:Loop = events;
        var same:Loop = events;
        Sys.println(loop == same);
        Sys.println(loop == Loop.defaultLoop());

        var n = 0;
        events.run(() -> n++);
        Sys.println([loop.alive(), loop.run(NOWAIT), n]);
        var id = events.repeat(() -> n += 10, 10000);
        loop.stop();
        Sys.println([loop.alive(), loop.run(DEFAULT), n]);
        Sys.println([loop.alive(), loop.run(ONCE), n]);
        events.run(() -> {
            ++n;
            loop.stop();
        });
        Sys.println([loop.alive(), loop.run(DEFAULT), n]);
        events.cancel(id);
        Sys.println([loop.alive(), loop.run(NOWAIT), n]);
        Sys.println(loop.close().isOk());
    }
}
