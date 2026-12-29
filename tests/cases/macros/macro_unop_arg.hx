class Main { macro static function foo(i:Int) return macro $v{i}; static function main() { trace(foo(~2)); } }
