class Main { static function f(x:Float = (function() return 0.)()) trace(x); static function main() f(); }
