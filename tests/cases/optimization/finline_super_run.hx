class B { public function new() { trace("B"); } }
class A extends B { public inline function new() { super(); trace("A"); } }
class Main { static function main() { var m = inline new A(); } }
