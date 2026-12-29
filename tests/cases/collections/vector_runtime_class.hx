class Main {
    static function main() {
        var v = haxe.ds.Vector.fromArrayCopy([1, 2, 3]);
        var d:Dynamic = v;
        var t = Type.getClass(d);
        trace(Type.typeof(v.toData()), t == eval.Vector, Type.resolveClass("eval.Vector") == t);
        trace(Std.isOfType(d, Array), Std.isOfType(d, eval.Vector), Std.isOfType(v.toArray(), Array));
        trace(Type.getInstanceFields(t), Type.getClassFields(t));
        trace(Type.createInstance(t, [2]), Type.createEmptyInstance(t));
    }
}
