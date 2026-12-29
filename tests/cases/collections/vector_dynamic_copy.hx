class Main {
    static function main() {
        var d:Dynamic = haxe.ds.Vector.fromArrayCopy([1, 2, 3]);
        var c:Dynamic = d.copy();
        c.blit(1, d, 0, 2);
        trace(c, d, d.join("/"), d.map((n:Int) -> n * n));
        trace(d.push == null, d.toString == null, d.toArray(), Type.typeof(c));
        var t:Dynamic = Type.getClass(c);
        trace(t.fromArrayCopy([4, 5]));
    }
}
