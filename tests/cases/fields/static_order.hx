import zz.P; import B; import A;
class Main { static var o = L.log("O"); static function main() { Sys.println(L.all); P.use(); B.use(); A.use(); new zz.Q(); Zed.x; } }
class Zed { public static var x = L.log("Zed"); public static var a = Later.f(); static function __init__() L.log("Zed.init"); }
class Later { static var q = L.log("Later"); public static function f() return new Made().v; }
class Made implements IM { static var q = L.log("Made"); public var v = L.log("Made.new"); public function new() { Deep.go(); } }
interface IM {}
class Deep { static var q = L.log("Deep"); public static function go() { return () -> Inner.k; } }
class Inner { public static var k = L.log("Inner"); }
