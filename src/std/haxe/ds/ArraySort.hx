package haxe.ds;

/** Stable merge sort working on the array in place. */
class ArraySort {
	public static function sort<T>(a:Array<T>, cmp:T->T->Int):Void {
		var n = a.length;
		if (n < 2) return;
		/* small runs by insertion, then bottom up merging */
		var run = 8, lo = 0;
		while (lo < n) {
			var hi = lo + run < n ? lo + run : n;
			var i = lo + 1;
			while (i < hi) {
				var x = a[i], j = i - 1;
				while (j >= lo && cmp(a[j], x) > 0) {
					a[j + 1] = a[j];
					j--;
				}
				a[j + 1] = x;
				i++;
			}
			lo = hi;
		}
		while (run < n) {
			var src = a.copy();
			lo = 0;
			while (lo < n) {
				var mid = lo + run < n ? lo + run : n;
				var hi = mid + run < n ? mid + run : n;
				var i = lo, j = mid, k = lo;
				while (i < mid && j < hi) a[k++] = cmp(src[i], src[j]) <= 0 ? src[i++] : src[j++];
				while (i < mid) a[k++] = src[i++];
				while (j < hi) a[k++] = src[j++];
				lo = hi;
			}
			run *= 2;
		}
	}
}
