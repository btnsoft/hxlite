class C { public final function f() {} public function new() {} }
class Main { static function main() { var a:{function f():Void;} = new C(); a.f(); } }
