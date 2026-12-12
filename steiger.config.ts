import fsd from '@feature-sliced/steiger-plugin';
import { type Config, defineConfig, type Rule } from 'steiger';

const config: Config<Rule[]> = defineConfig([
  ...fsd.configs.recommended,
  {
    rules: {
      /**
       * @see https://github.com/feature-sliced/steiger/pull/314
       * TODO: Delete once released after @feature-sliced/steiger-plugin 0.8.2
       */
      'fsd/typo-in-layer-name': 'off',
    },
  },
]);

export default config;
