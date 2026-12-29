class Main {
    static function main() {
        var l = new List<Int>();
        l.add(7);
        var d:Dynamic = l;
        trace(l, d, d.first != null, d.add != null, d.toString != null);
        var make = l.first;
        trace(make(), d.join == null, d.iterator == null);
    }
}
