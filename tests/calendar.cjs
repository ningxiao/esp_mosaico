const assert = require('node:assert/strict');
const countdown = require('../projects/christmas_ai/sim/calendar.js');
for (const [at,value] of [
  [0, '等待校时'],
  [Date.parse('2026-12-24T15:59:59.850Z'), '距圣诞 0天 00:00:01'],
  [Date.parse('2026-12-24T16:00:00Z'), '圣诞快乐'],
  [Date.parse('2026-12-25T15:59:59Z'), '圣诞快乐'],
  [Date.parse('2026-12-25T16:00:00Z'), '距圣诞 364天 00:00:00'],
  [Date.parse('2027-12-25T16:00:00Z'), '距圣诞 365天 00:00:00'],
]) assert.equal(countdown(at),value);
