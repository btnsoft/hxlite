class Main { function new() {} @:pure function test() { trace(1); } static function main() { var m = new Main(); m.test(); try m.test() catch(e:haxe.Exception) trace(2); } }
