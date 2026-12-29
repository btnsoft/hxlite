class O { public function new() {} public var n:O = null; public var i = 0; public var a = [1]; }
class Main { static function main() { var o:O = null; o?.a[0] += 1; } }
