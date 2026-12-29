class Main { macro static function foo(i:Array<Int>) return macro $v{i}; static function main() { trace(foo([1,2])); trace(foo([-1, ~2])); } }
