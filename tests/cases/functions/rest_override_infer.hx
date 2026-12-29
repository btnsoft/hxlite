import haxe.Rest;
class P { public function new() {} public function m(rest):Rest<Int> { return rest; } }
class C extends P { override public function m(rest:Rest<Int>):Rest<Int> { return super.m(...rest); } }
class Main { static function main() { trace(new C().m(1,2)); } }
