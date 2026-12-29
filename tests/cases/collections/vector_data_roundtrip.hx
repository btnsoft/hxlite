import haxe.ds.Vector;
class Main {
    static function main() {
        var a = Vector.fromArrayCopy([2, 7]);
        var raw:eval.Vector<Int> = a.toData();
        raw[0] = 5;
        var b = Vector.fromData(raw);
        b[1] = 11;
        var c = Vector.fromData(new eval.Vector<Int>(3));
        trace(a == b, a[0], b[1], c.length);
    }
}
