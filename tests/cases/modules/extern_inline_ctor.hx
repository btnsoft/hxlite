class I { public var b:Int; extern public inline function new(a:Int) {} }
class Main { static function main() { var c = new I(3); trace(c.b); } }
