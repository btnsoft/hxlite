@:generic class G<@:const T> { public function new() {} public function foo() return T; }
class Main { static function main() { var a = new G(); trace(a.foo()+2); } }
