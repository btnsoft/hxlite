@:generic class Main extends B { static function main() { var m = new Main(); m.t(); } function t() trace(2); }
class B { public function new() {} }
