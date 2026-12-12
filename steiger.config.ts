import fsd from '@feature-sliced/steiger-plugin';
import { type Config, defineConfig, type Rule } from 'steiger';

const config: Config<Rule[]> = defineConfig([
  ...fsd.configs.recommended,
  {
    rules: {
      'fsd/shared-lib-grouping': 'off',
      'fsd/typo-in-layer-name': 'off',
    },
  },
]);

export default config;
