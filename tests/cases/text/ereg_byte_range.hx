class Main {
    static function main() {
        var r = ~/\w+/g;
        Sys.println(r.matchSub("ééa,é", 2));
        var p = r.matchedPos();
        Sys.println(p.pos + "," + p.len + "," + r.matched(0) + "," + r.matchedLeft());
        Sys.println(r.matchSub("aéa", 0, 3));
        Sys.println(r.matched(0) + "," + r.matchedRight());
        Sys.println(r.matchSub("aéa", 4));
        Sys.println(r.matched(0));
    }
}
