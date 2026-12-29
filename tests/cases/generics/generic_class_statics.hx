@:generic class G<T> { public static var q = 1; public function new() {} }
class Main { static function main() { new G<Int>(); } }
