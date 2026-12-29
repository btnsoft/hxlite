@:generic class G<T> { public function new() {} }
class Main { static function main() { for (x in new G<String>()) {} } }
