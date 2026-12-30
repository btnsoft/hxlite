import eval.luv.Loop;

class Main {
    static function main() {
        var loop = Loop.init().resolve();
        var n = loop.now();
        Sys.println(n > eval.integers.UInt64.ZERO);
        Sys.println(loop.alive());
        Sys.println(loop.run(NOWAIT));
        loop.updateTime();
        Sys.println(loop.now() >= n);
        loop.stop();
        Sys.println(loop.run(DEFAULT));
        Sys.println(loop.close().isOk());
        var e:Loop = sys.thread.Thread.current().events;
        Sys.println(e.alive());
        Sys.println(Loop.defaultLoop().alive());
    }
}
