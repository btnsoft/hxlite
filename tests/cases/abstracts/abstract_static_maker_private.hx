abstract M(Float) { static function _new(a:Float):Float return a; @:to function f():Float return this; } class Main { static function main() { trace((new M(3):Float)); } }
