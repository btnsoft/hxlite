import eval.luv.Time;

class Main {
    static function main() {
        var start = Sys.time();
        var t = Time.getTimeOfDay().resolve();
        var now = Std.parseFloat(t.sec.toString()) + t.usec / 1000000;
        Sys.println(now >= start - 0.001 && now <= Sys.time() + 0.001);
        Sys.println(t.usec >= 0 && t.usec < 1000000);
    }
}
