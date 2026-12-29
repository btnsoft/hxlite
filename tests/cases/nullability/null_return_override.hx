interface Named { function name():String; function all(s:String, t:Array<Int>):Null<String>; }
class A implements Named { public function new() {} public function name() { return null; } public function all(s:String, t) { return s; } public function pick() { return null; } }
class B extends A { override function name() { return null; } override function pick() { return "b"; } }
class Main { static function main() { var n:Named = new B(); trace(n.name(), n.all("x", []), new B().pick(), new A().pick()); } }
