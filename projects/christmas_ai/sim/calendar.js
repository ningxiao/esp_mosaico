'use strict';
// Count complete seconds left until Dec 25 in UTC+8, independent of the browser timezone.
function christmasCountdown(now) {
  if (!Number.isFinite(now) || now < 1704038400000) return '等待校时';
  const beijing = new Date(now + 8 * 3600000);
  const year = beijing.getUTCFullYear();
  let target = Date.UTC(year, 11, 25);
  if (beijing >= target && beijing < target + 86400000) return '圣诞快乐';
  if (beijing > target) target = Date.UTC(year+1, 11, 25);
  const seconds = Math.ceil((target - beijing.getTime()) / 1000);
  const two = n => String(Math.floor(n)).padStart(2, '0');
  return '距圣诞 '+Math.floor(seconds / 86400)+'天 '+two(seconds / 3600 % 24)+':'+
    two(seconds / 60 % 60)+':'+two(seconds % 60);
}
if (typeof module !== 'undefined') module.exports=christmasCountdown;
