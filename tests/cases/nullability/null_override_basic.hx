interface G<V> { function get():V; }
class M implements G<Int> { public function new() {} public function get():Null<Int> return 1; }
class Main { static function main() trace(new M().get()); }
