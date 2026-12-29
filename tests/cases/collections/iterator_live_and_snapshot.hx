class Main {
    static function main() {
        var a = [1, 2];
        var live = a.iterator();
        var d:Dynamic = a;
        var snap = d.iterator();
        d[0] = 88;
        d.pop();
        Sys.println([Std.string(snap), snap.next(), snap.next(), snap.next(), snap.hasNext()]);
        Sys.println([Std.string(live), live.next(), live.hasNext()]);
    }
}
