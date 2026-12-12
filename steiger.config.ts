import fsd from '@feature-sliced/steiger-plugin';
import { type Config, defineConfig, type Rule } from 'steiger';

const recommended: Config<Rule[]> = fsd.configs.recommended;
const recommendedRuleNames = recommended.flatMap((config) =>
  'rules' in config && config.rules ? Object.keys(config.rules) : [],
);

const config: Config<Rule[]> = defineConfig([
  ...recommended,
  {
    rules: Object.fromEntries(
      recommendedRuleNames.map((name): [string, 'warn'] => [name, 'warn']),
    ),
  },
  {
    rules: {
      'fsd/shared-lib-grouping': 'off',
      'fsd/typo-in-layer-name': 'off',
    },
  },
]);

export default config;
