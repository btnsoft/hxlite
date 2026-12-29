class H extends G<Int> { public function new() super(1); }
class Main { static function main() trace(new H().v); }
