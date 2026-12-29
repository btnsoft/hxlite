class Main {
    static inline var K = 86400000;
    static var plain:Float = 86400000;
    static var negative:Float = -86400000;
    static var nullable:Null<Float> = 86400000;
    static var named:Float = K;
    static inline var folded:Float = 1000 * 86400;
    static var product:Float = 1000 * 86400;
    static var grouped:Float = (86400000);
    var member:Float = 86400000;

    function new() {}

    static function main() {
        var n = 16632;
        trace(n * plain, n * negative, n * nullable, n * named, n * folded);
        trace(n * new Main().member, 2147483647 + plain);
        trace(n * product, n * grouped); // these stay Int
        var local:Float = 86400000;
        trace(n * local);
        trace(plain, Type.typeof(plain));
    }
}
