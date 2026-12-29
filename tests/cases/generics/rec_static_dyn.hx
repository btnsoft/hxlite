class Main { static function f(t) { for (c in (t.children:Array<Dynamic>)) f(c); f(t.next); } static function main() trace(1); }
