abstract C(String) { public var s(get, set):Dynamic; function get_s() return null; public function set_s(v = "a") return null; public function new() this = ""; }
class Main { static function main() { new C().set_s(1); trace(1); } }
