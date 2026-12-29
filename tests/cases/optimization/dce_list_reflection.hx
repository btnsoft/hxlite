class Main {
    static function main() {
        var l = new List<Int>();
        var d:Dynamic = l;
        trace(d, d.first != null, d.filter != null, d.iterator != null);
        trace(Type.getInstanceFields(Type.getClass(d)));
    }
}
