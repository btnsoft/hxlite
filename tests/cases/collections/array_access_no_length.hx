class NoLen implements ArrayAccess<Int> { public function new() {} } class Main { static function main() { for (x in new NoLen()) trace(x); } }
