class B { public function new() {} }
class Main extends B { public inline function new() { super(); } static function main() { var m = inline new Main(); } }
